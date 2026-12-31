#include "BTProbe.hpp"
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <libkern/libkern.h>
#include <mach/kmod.h>
extern "C" int printf(const char *format, ...);

// Required kmod_info record: without _kmod_info symbol OpenCore Link.c refuses to
// link the kext (EFI_LOAD_ERROR) and XNU OSKext refuses to load it.
extern "C" {
static kern_return_t BTProbeKmodStart(kmod_info_t *, void *) { return KERN_SUCCESS; }
static kern_return_t BTProbeKmodStop(kmod_info_t *, void *) { return KERN_SUCCESS; }

__attribute__((used))
kmod_info_t kmod_info = {
    0, KMOD_INFO_VERSION, static_cast<uint32_t>(-1),
    "local.cleanroom.btprobe", "1.1.0", -1, 0, 0, 0, 0,
    BTProbeKmodStart, BTProbeKmodStop
};
}

static const char *kClassNames[10] = {
    "VirtualSMC",
    "AppleSMC",
    "Dont_Steal_Mac_OS_X",
    "IOPCIBridge",
    "AppleACPIPlatformExpert",
    "IOHDIXController",
    "IOPCIDevice",
    "AppleACPICPU",
    "VirtualSMCProvider",
    "IOACPIPlatformDevice"
};

static volatile uint32_t gCounts[10] = {0};

OSDefineMetaClassAndStructors(BTProbe, IOService)

bool BTProbe::init(OSDictionary *dictionary) {
    if (!IOService::init(dictionary)) return false;
    wl = nullptr;
    timer = nullptr;
    tickCount = 0;
    notifMask = 0;
    return true;
}

bool BTProbe::notifyCallback(void *target, void *refCon, IOService *newService, IONotifier *notifier) {
    uintptr_t idx = reinterpret_cast<uintptr_t>(refCon);
    (void)target;
    (void)newService;
    (void)notifier;
    if (idx < 10) {
        gCounts[idx] = gCounts[idx] + 1;
    }
    return true; // keep notification persistent
}

void BTProbe::timerCallback(OSObject *owner, IOTimerEventSource *sender) {
    BTProbe *self = OSDynamicCast(BTProbe, owner);
    (void)sender;
    if (self) {
        self->sample();
        self->timer->setTimeoutMS(2000);
    }
}

void BTProbe::sample() {
    tickCount++;
    // Print-only via printf (direct console write). Zero registry traversal / zero locks.
    printf("\nBT2 t=%u ok=%03x v=%u a=%u d=%u b=%u\n",
           tickCount, notifMask,
           (uint32_t)gCounts[0], (uint32_t)gCounts[1], (uint32_t)gCounts[2], (uint32_t)gCounts[3]);
    printf("BT2 P=%u z=%u x=%u h=%u p=%u c=%u\n",
           (uint32_t)gCounts[8], (uint32_t)gCounts[9], (uint32_t)gCounts[4],
           (uint32_t)gCounts[5], (uint32_t)gCounts[6], (uint32_t)gCounts[7]);
}

bool BTProbe::start(IOService *provider) {
    printf("\n=== BTPROBE v2 STARTED OK ===\n");
    if (!IOService::start(provider)) {
        printf("BTP2: super::start failed\n");
        return false;
    }
    registerService();
    printf("BTP2: registerService done\n");

    for (int i = 0; i < 10; i++) {
        OSDictionary *m = OSDictionary::withCapacity(2);
        if (!m) {
            printf("BTP2: dict alloc failed idx=%d\n", i);
            continue;
        }
        OSString *cs = OSString::withCString(kClassNames[i]);
        if (cs) {
            m->setObject("IOClass", cs);
            cs->release();
        }
        IONotifier *n = IOService::addMatchingNotification(
            gIOFirstPublishNotification, m, &BTProbe::notifyCallback,
            nullptr, reinterpret_cast<void *>(static_cast<uintptr_t>(i)), 0);
        m->release();
        if (n) {
            notifMask |= (1u << i);
            // Intentionally keep IONotifier retained so notification stays persistent.
        }
    }
    printf("BTP2: notif mask=%03x\n", notifMask);

    wl = IOWorkLoop::workLoop();
    timer = IOTimerEventSource::timerEventSource(
        kIOTimerEventSourceOptionsPriorityWorkLoop, this, &BTProbe::timerCallback);
    if (wl && timer) {
        wl->addEventSource(timer);
        timer->setTimeoutMS(2000);
        printf("BTP2: timer armed OK (every 2s)\n");
    } else {
        printf("BTP2: timer/workloop create FAILED wl=%p timer=%p\n", (void *)wl, (void *)timer);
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
