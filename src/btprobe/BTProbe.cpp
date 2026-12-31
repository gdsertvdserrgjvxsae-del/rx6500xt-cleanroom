#include "BTProbe.hpp"
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <libkern/libkern.h>
#include <mach/kmod.h>

extern "C" int printf(const char *format, ...);
extern "C" int strcmp(const char *s1, const char *s2);

// Required kmod_info record: without _kmod_info symbol OpenCore rejects injection.
extern "C" {
static kern_return_t BTProbeKmodStart(kmod_info_t *, void *) { return KERN_SUCCESS; }
static kern_return_t BTProbeKmodStop(kmod_info_t *, void *) { return KERN_SUCCESS; }

__attribute__((used))
kmod_info_t kmod_info = {
    0, KMOD_INFO_VERSION, static_cast<uint32_t>(-1),
    "local.cleanroom.btprobe", "1.2.0", -1, 0, 0, 0, 0,
    BTProbeKmodStart, BTProbeKmodStop
};
}

// Order must match sample() labels.
static const char *kClassNames[10] = {
    "VirtualSMC",              // 0 -> v
    "AppleSMC",                // 1 -> a
    "Dont_Steal_Mac_OS_X",     // 2 -> d
    "IOPCIBridge",             // 3 -> b (includes subclasses e.g. IOPCI2PCIBridge)
    "VirtualSMCProvider",      // 4 -> P
    "AppleACPIPlatformExpert", // 5 -> x
    "IOPCIDevice",             // 6 -> p (includes subclasses)
    "AppleACPICPU",            // 7 -> c
    "IOHDIXController",        // 8 -> h
    "IOACPIPlatformDevice"     // 9 -> z
};

static volatile uint32_t gCounts[10] = {0};
static volatile uint32_t gTotalPub = 0;
static volatile uint32_t gTotalMat = 0;

OSDefineMetaClassAndStructors(BTProbe, IOService)

bool BTProbe::init(OSDictionary *dictionary) {
    if (!IOService::init(dictionary)) return false;
    wl = nullptr;
    timer = nullptr;
    tickCount = 0;
    notifMask = 0;
    return true;
}

bool BTProbe::pubCallback(void *target, void *refCon, IOService *newService, IONotifier *notifier) {
    (void)target; (void)refCon; (void)notifier;
    gTotalPub = gTotalPub + 1;
    if (!newService) return true;

    const OSMetaClass *mc = newService->getMetaClass();
    int depth = 0;
    for (; mc != nullptr && depth < 16; mc = mc->getSuperClass(), depth++) {
        const char *cn = mc->getClassName();
        if (!cn) continue;
        for (int i = 0; i < 10; i++) {
            if (strcmp(cn, kClassNames[i]) == 0) {
                gCounts[i] = gCounts[i] + 1;
            }
        }
    }
    return true;
}

bool BTProbe::matCallback(void *target, void *refCon, IOService *newService, IONotifier *notifier) {
    (void)target; (void)refCon; (void)newService; (void)notifier;
    gTotalMat = gTotalMat + 1;
    return true;
}

void BTProbe::timerCallback(OSObject *owner, IOTimerEventSource *sender) {
    BTProbe *self = OSDynamicCast(BTProbe, owner);
    if (self) {
        self->sample();
        if (self->timer) self->timer->setTimeoutMS(2000);
    }
}

void BTProbe::sample() {
    tickCount++;
    printf("\nBT3 t=%u pub=%u mat=%u v=%u a=%u d=%u\n",
           tickCount, (uint32_t)gTotalPub, (uint32_t)gTotalMat,
           (uint32_t)gCounts[0], (uint32_t)gCounts[1], (uint32_t)gCounts[2]);
    printf("BT3 b=%u P=%u x=%u p=%u c=%u\n",
           (uint32_t)gCounts[3], (uint32_t)gCounts[4], (uint32_t)gCounts[5],
           (uint32_t)gCounts[6], (uint32_t)gCounts[7]);
}

bool BTProbe::start(IOService *provider) {
    printf("\n=== BTPROBE v3 STARTED OK ===\n");
    if (!IOService::start(provider)) {
        printf("BTP3: super::start failed\n");
        return false;
    }
    registerService();
    printf("BTP3: registerService done\n");

    OSDictionary *empty1 = OSDictionary::withCapacity(0);
    OSDictionary *empty2 = OSDictionary::withCapacity(0);
    if (empty1) {
        IONotifier *n1 = IOService::addMatchingNotification(
            gIOFirstPublishNotification, empty1, &BTProbe::pubCallback,
            nullptr, nullptr, 0);
        empty1->release();
        if (n1) notifMask |= 1;
    }
    if (empty2) {
        IONotifier *n2 = IOService::addMatchingNotification(
            gIOFirstMatchNotification, empty2, &BTProbe::matCallback,
            nullptr, nullptr, 0);
        empty2->release();
        if (n2) notifMask |= 2;
    }
    printf("BTP3: notif ok=%02x pub=%u\n", notifMask, (uint32_t)gTotalPub);

    wl = IOWorkLoop::workLoop();
    timer = IOTimerEventSource::timerEventSource(
        kIOTimerEventSourceOptionsPriorityWorkLoop, this, &BTProbe::timerCallback);
    if (wl && timer) {
        wl->addEventSource(timer);
        timer->setTimeoutMS(2000);
        printf("BTP3: timer armed OK (every 2s)\n");
    } else {
        printf("BTP3: timer/workloop FAILED wl=%p timer=%p\n", (void *)wl, (void *)timer);
    }

    sample();
    return true;
}

void BTProbe::stop(IOService *provider) {
    if (timer) timer->cancelTimeout();
    if (wl && timer) wl->removeEventSource(timer);
    if (timer) { timer->release(); timer = nullptr; }
    if (wl) { wl->release(); wl = nullptr; }
    IOService::stop(provider);
}
