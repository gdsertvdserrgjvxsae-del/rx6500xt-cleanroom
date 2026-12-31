// BTProbe.cpp - Read-only IOKit registry state reporter.
// Repeats compact status lines on screen every 3s so one still photo suffices.
// Never opens or writes hardware registers, never patches anything.

#include <IOKit/IOLib.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/libkern.h>
#include <string.h>
#include "BTProbe.hpp"

OSDefineMetaClassAndStructors(BTProbe, IOService)

namespace {
bool ClassChainHas(IOService *s, const char *name) {
    if (!s) return false;
    for (const OSMetaClass *mc = s->getMetaClass(); mc; mc = mc->getSuperClass()) {
        const char *cn = mc->getClassName();
        if (cn && strcmp(cn, name) == 0) return true;
    }
    return false;
}

bool ContainsPart(const char *hay, const char *needle) {
    if (!hay || !needle || !*needle) return false;
    for (const char *p = hay; *p; p++) {
        const char *h = p, *n = needle;
        while (*n && *h == *n) { h++; n++; }
        if (!*n) return true;
    }
    return false;
}

bool ClassChainHasPart(IOService *s, const char *part) {
    if (!s) return false;
    for (const OSMetaClass *mc = s->getMetaClass(); mc; mc = mc->getSuperClass()) {
        const char *cn = mc->getClassName();
        if (cn && ContainsPart(cn, part)) return true;
    }
    return false;
}
} // namespace

bool BTProbe::init(OSDictionary *dictionary) {
    if (!IOService::init(dictionary)) return false;
    wl = nullptr;
    timer = nullptr;
    tickCount = 0;
    return true;
}

bool BTProbe::start(IOService *provider) {
    if (!IOService::start(provider)) return false;
    registerService();

    wl = IOWorkLoop::workLoop();
    timer = IOTimerEventSource::timerEventSource(
        kIOTimerEventSourceOptionsPriorityWorkLoop, this, &BTProbe::timerCallback);
    if (wl && timer) {
        wl->addEventSource(timer);
        timer->setTimeoutMS(3000);
        IOLog("\n=== BTPROBE v1 STARTED OK (repeats every 3s) ===\n");
        sample();
        return true;
    }

    IOLog("BTPROBE: FAILED to create timer/workloop (wl=%p timer=%p)\n", (void *)wl, (void *)timer);
    return true;
}

void BTProbe::stop(IOService *provider) {
    if (timer) timer->cancelTimeout();
    if (wl && timer) wl->removeEventSource(timer);
    if (timer) { timer->release(); timer = nullptr; }
    if (wl) { wl->release(); wl = nullptr; }
    IOService::stop(provider);
}

void BTProbe::timerCallback(OSObject *owner, IOTimerEventSource *sender) {
    BTProbe *self = OSDynamicCast(BTProbe, owner);
    if (self) self->sample();
    if (sender) sender->setTimeoutMS(3000);
}

void BTProbe::sample() {
    tickCount++;
    int vp = 0, vObj = 0, vReg = 0, aObj = 0, aReg = 0, dObj = 0, dReg = 0;
    int bObj = 0, bReg = 0, pcid = 0, cpu = 0, iap = 0, ir = 0;
    int stuckShown = 0;
    char stuckLines[3][128];
    stuckLines[0][0] = stuckLines[1][0] = stuckLines[2][0] = 0;

    IORegistryIterator *it = IORegistryIterator::iterateOver(
        IORegistryEntry::getRegistryRoot(), gIOServicePlane, kIORegistryIterateRecursively);
    if (!it) {
        IOLog("BT t=%u iterator=NULL\n", tickCount);
        return;
    }

    int guard = 0;
    while (IORegistryEntry *e = it->getNextObject()) {
        if (++guard > 50000) break;
        IOService *s = OSDynamicCast(IOService, e);
        if (!s) continue;
        bool reg = (s->getState() & kIOServiceRegisteredState) != 0;

        if (ClassChainHas(s, "VirtualSMCProvider")) vp++;
        if (ClassChainHas(s, "VirtualSMC")) {
            vObj++; if (reg) vReg++;
            if (!reg && stuckShown < 3) {
                IOService *p = s->getProvider();
                snprintf(stuckLines[stuckShown], sizeof(stuckLines[0]),
                         "BTS stuck VirtualSMC prov=%s obj=0x%qx", p ? p->getName() : "?", (uint64_t)s->getRegistryEntryID());
                stuckShown++;
            }
        }
        if (ClassChainHas(s, "AppleSMC")) {
            aObj++; if (reg) aReg++;
            if (!reg && stuckShown < 3) {
                IOService *p = s->getProvider();
                snprintf(stuckLines[stuckShown], sizeof(stuckLines[0]),
                         "BTS stuck AppleSMC prov=%s obj=0x%qx", p ? p->getName() : "?", (uint64_t)s->getRegistryEntryID());
                stuckShown++;
            }
        }
        if (ClassChainHas(s, "Dont_Steal_Mac_OS_X")) { dObj++; if (reg) dReg++; }
        if (ClassChainHasPart(s, "IOPCIBridge")) {
            bObj++; if (reg) bReg++;
            if (!reg && stuckShown < 3) {
                IOService *p = s->getProvider();
                snprintf(stuckLines[stuckShown], sizeof(stuckLines[0]),
                         "BTS stuck %s name=%s", s->getMetaClass()->getClassName(), p ? p->getName() : "?");
                stuckShown++;
            }
        }
        if (reg && ClassChainHasPart(s, "IOPCIDevice")) pcid++;
        if (reg && ClassChainHasPart(s, "AppleACPICPU")) cpu++;
        if (reg && (ClassChainHasPart(s, "AppleAPIC") || ClassChainHasPart(s, "IOAPIC"))) iap++;
        if (reg && ClassChainHas(s, "IOResources")) ir = 1;
    }
    it->release();

    // Also count IOResources direct children that are registered (probe live progress)
    int irChildren = 0;
    IOService *ior = nullptr;
    IORegistryIterator *it2 = IORegistryIterator::iterateOver(
        IORegistryEntry::getRegistryRoot(), gIOServicePlane, 0);
    if (it2) {
        while (IORegistryEntry *e = it2->getNextObject()) {
            if (ClassChainHas(OSDynamicCast(IOService, e), "IOResources")) { ior = OSDynamicCast(IOService, e); break; }
        }
        it2->release();
    }
    if (ior) {
        OSIterator *cit = ior->getChildIterator(gIOServicePlane);
        if (cit) {
            while (IORegistryEntry *ce = (IORegistryEntry *)cit->getNextObject()) {
                IOService *cs = OSDynamicCast(IOService, ce);
                if (cs && (cs->getState() & kIOServiceRegisteredState)) irChildren++;
            }
            cit->release();
        }
    }

    IOLog("BT t=%u vp=%d v=%d/%d asmc=%d/%d dsm=%d/%d ir=%d\n", tickCount, vp, vReg, vObj, aReg, aObj, dReg, dObj, irChildren);
    IOLog("BT2 br=%d/%d pcid=%d cpu=%d iap=%d irflag=%d\n", bReg, bObj, pcid, cpu, iap, ir);
    for (int i = 0; i < stuckShown; i++) IOLog("%s\n", stuckLines[i]);
}
