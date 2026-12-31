#include "BTProbe.hpp"
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IORegistryIterator.h>
#include <libkern/libkern.h>
#include <mach/kmod.h>

extern "C" int printf(const char *format, ...);
extern "C" int strcmp(const char *s1, const char *s2);

extern "C" {
static kern_return_t BTProbeKmodStart(kmod_info_t *, void *) { return KERN_SUCCESS; }
static kern_return_t BTProbeKmodStop(kmod_info_t *, void *) { return KERN_SUCCESS; }

__attribute__((used))
kmod_info_t kmod_info = {
    0, KMOD_INFO_VERSION, static_cast<uint32_t>(-1),
    "local.cleanroom.btprobe", "1.3.0", -1, 0, 0, 0, 0,
    BTProbeKmodStart, BTProbeKmodStop
};
}

// 12 classes: 0..9 plus 10 (IOACPIPlatformDevice), 11 (IOHDIXController)
static const char *kClassNames[12] = {
    "VirtualSMC",               // 0 v
    "AppleSMC",                 // 1 a
    "Dont_Steal_Mac_OS_X",      // 2 d
    "IOPCIBridge",              // 3 b
    "VirtualSMCProvider",       // 4 P
    "AppleACPIPlatformExpert",  // 5 x
    "IOPCIDevice",              // 6 p
    "AppleACPICPU",             // 7 c
    "IOACPIPlatformDevice",     // 8 z
    "IOHDIXController",         // 9 h
    "AppleSMC",                 // 10 placeholder unused
    "IOAPIC"                    // 11 unused in print
};

// Shared snapshot protected by seqlock (writer = walk thread, reader = beat thread).
static volatile uint32_t gSeq = 0;
struct SnapData {
    uint32_t walkDone;
    uint32_t walkStart;
    uint32_t totalNodes;
    uint32_t reg[12];
    uint32_t cnt[12];
};
static volatile SnapData gSnap;
static SnapData gLocal;

OSDefineMetaClassAndStructors(BTProbe, IOService)

bool BTProbe::init(OSDictionary *dictionary) {
    if (!IOService::init(dictionary)) return false;
    wlBeat = nullptr;
    timerBeat = nullptr;
    wlWalk = nullptr;
    timerWalk = nullptr;
    tickCount = 0;
    return true;
}

void BTProbe::walkTimerCallback(OSObject *owner, IOTimerEventSource *sender) {
    BTProbe *self = OSDynamicCast(BTProbe, owner);
    (void)sender;
    if (!self) return;

    __sync_synchronize();
    gSeq = gSeq + 1;
    __sync_synchronize();
    gSnap.walkStart = gSnap.walkStart + 1;
    __sync_synchronize();
    gSeq = gSeq + 1;
    __sync_synchronize();

    IORegistryIterator *it = IORegistryIterator::iterateOver(
        IORegistryEntry::getRegistryRoot(), gIOServicePlane, kIORegistryIterateRecursively);
    if (it) {
        uint32_t total = 0;
        uint32_t reg[12] = {0};
        uint32_t cnt[12] = {0};

        IORegistryEntry *entry = nullptr;
        while ((entry = it->getNextObject()) != nullptr) {
            total++;
            IOService *svc = OSDynamicCast(IOService, entry);
            uint32_t st = svc ? svc->getState() : 0;
            bool isReg = (st & 0x02) != 0;

            const OSMetaClass *mc = entry->getMetaClass();
            int depth = 0;
            for (; mc != nullptr && depth < 16; mc = mc->getSuperClass(), depth++) {
                const char *cn = mc->getClassName();
                if (!cn) continue;
                for (int i = 0; i < 12; i++) {
                    if (strcmp(cn, kClassNames[i]) == 0) {
                        cnt[i]++;
                        if (isReg) reg[i]++;
                    }
                }
            }
        }
        it->release();

        __sync_synchronize();
        gSeq = gSeq + 1;
        __sync_synchronize();
        gSnap.totalNodes = total;
        for (int i = 0; i < 12; i++) { gSnap.reg[i] = reg[i]; gSnap.cnt[i] = cnt[i]; }
        gSnap.walkDone = gSnap.walkDone + 1;
        __sync_synchronize();
        gSeq = gSeq + 1;
        __sync_synchronize();
    }

    self->timerWalk->setTimeoutMS(3000);
}

void BTProbe::beatTimerCallback(OSObject *owner, IOTimerEventSource *sender) {
    BTProbe *self = OSDynamicCast(BTProbe, owner);
    (void)sender;
    if (!self) return;
    self->beatSample();
    if (self->timerBeat) self->timerBeat->setTimeoutMS(2000);
}

void BTProbe::beatSample() {
    tickCount++;
    // Lock-free seqlock read into stack struct.
    uint32_t t;
    uint32_t s0, s1;
    SnapData local;
    int tries = 0;
    do {
        s0 = gSeq;
        __sync_synchronize();
        local.walkDone = gSnap.walkDone;
        local.walkStart = gSnap.walkStart;
        local.totalNodes = gSnap.totalNodes;
        for (int i = 0; i < 12; i++) { local.reg[i] = gSnap.reg[i]; local.cnt[i] = gSnap.cnt[i]; }
        __sync_synchronize();
        s1 = gSeq;
        if (s0 == s1 && (s0 & 1) == 0) break;
    } while (++tries < 4);

    printf("\nBT4 t=%u w=%u/%u nodes=%u\n",
           tickCount, local.walkDone, local.walkStart, local.totalNodes);
    printf("BT4 v=%u/%u a=%u/%u d=%u/%u\n",
           local.reg[0], local.cnt[0], local.reg[1], local.cnt[1], local.reg[2], local.cnt[2]);
    printf("BT4 P=%u/%u x=%u/%u c=%u/%u\n",
           local.reg[4], local.cnt[4], local.reg[5], local.cnt[5], local.reg[7], local.cnt[7]);
    printf("BT4 b=%u/%u p=%u/%u z=%u/%u\n",
           local.reg[3], local.cnt[3], local.reg[6], local.cnt[6], local.reg[8], local.cnt[8]);
    (void)t;
}

bool BTProbe::start(IOService *provider) {
    printf("\n=== BTPROBE v4 STARTED OK ===\n");
    if (!IOService::start(provider)) {
        printf("BTP4: super::start failed\n");
        return false;
    }
    registerService();
    printf("BTP4: registerService done\n");

    wlBeat = IOWorkLoop::workLoop();
    timerBeat = IOTimerEventSource::timerEventSource(
        kIOTimerEventSourceOptionsPriorityWorkLoop, this, &BTProbe::beatTimerCallback);
    if (wlBeat && timerBeat) {
        wlBeat->addEventSource(timerBeat);
        timerBeat->setTimeoutMS(2000);
        printf("BTP4: beat timer armed OK\n");
    } else {
        printf("BTP4: beat timer FAILED\n");
    }

    wlWalk = IOWorkLoop::workLoop();
    timerWalk = IOTimerEventSource::timerEventSource(
        kIOTimerEventSourceOptionsPriorityWorkLoop, this, &BTProbe::walkTimerCallback);
    if (wlWalk && timerWalk) {
        wlWalk->addEventSource(timerWalk);
        timerWalk->setTimeoutMS(500); // first walk soon after start
        printf("BTP4: walk timer armed OK\n");
    } else {
        printf("BTP4: walk timer FAILED\n");
    }

    return true;
}

void BTProbe::stop(IOService *provider) {
    if (timerBeat) timerBeat->cancelTimeout();
    if (wlBeat && timerBeat) wlBeat->removeEventSource(timerBeat);
    if (timerBeat) { timerBeat->release(); timerBeat = nullptr; }
    if (wlBeat) { wlBeat->release(); wlBeat = nullptr; }
    if (timerWalk) timerWalk->cancelTimeout();
    if (wlWalk && timerWalk) wlWalk->removeEventSource(timerWalk);
    if (timerWalk) { timerWalk->release(); timerWalk = nullptr; }
    if (wlWalk) { wlWalk->release(); wlWalk = nullptr; }
    IOService::stop(provider);
}
