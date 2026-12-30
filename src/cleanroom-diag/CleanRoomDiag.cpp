// CleanRoomDiag.cpp
// Passive observation node. Public IOKit KPIs only (libkern/OSData/OSNumber/OSString, IOLog, sysctl).

#include <IOKit/IOLib.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>
#include <string.h>
#include <libkern/sysctl.h>
#include "CleanRoomDiag.hpp"

OSDefineMetaClassAndStructors(CleanRoomDiag, IOService)

namespace {
bool ReadU32FromEntry(IOService *entry, const char *key, uint32_t &out) {
    OSObject *obj = entry->getProperty(key);
    if (!obj) return false;
    if (OSData *d = OSDynamicCast(OSData, obj)) {
        if (d->getLength() >= sizeof(uint32_t) && d->getBytesNoCopy()) {
            uint32_t val = 0;
            memcpy(&val, d->getBytesNoCopy(), sizeof(uint32_t));
            out = val;
            return true;
        }
    } else if (OSNumber *n = OSDynamicCast(OSNumber, obj)) {
        out = n->unsigned32BitValue();
        return true;
    }
    return false;
}

uint32_t GetNumberProp(IOService *self, const char *key, uint32_t fallback) {
    OSObject *obj = self->getProperty(key);
    OSNumber *n = OSDynamicCast(OSNumber, obj);
    return n ? n->unsigned32BitValue() : fallback;
}
} // namespace

bool CleanRoomDiag::init(OSDictionary *dictionary) {
    if (!IOService::init(dictionary)) return false;
    IOLog("CleanRoomDiag: init (passive observer; no MMIO/SMU access)\n");
    return true;
}

bool CleanRoomDiag::CheckProviderIdentity(IOService *provider, uint32_t &vendor, uint32_t &device,
                                          uint32_t &subVendor, uint32_t &subDevice, uint32_t &revision) const {
    vendor = device = subVendor = subDevice = revision = 0;
    if (!provider) return false;
    bool okV = ReadU32FromEntry(provider, "vendor-id", vendor);
    bool okD = ReadU32FromEntry(provider, "device-id", device);
    ReadU32FromEntry(provider, "subsystem-vendor-id", subVendor);
    ReadU32FromEntry(provider, "subsystem-id", subDevice);
    ReadU32FromEntry(provider, "revision-id", revision);
    // PCI vendor/device/subsystem IDs are 16-bit fields carried in 32-bit properties.
    vendor &= 0xFFFFu;
    device &= 0xFFFFu;
    subVendor &= 0xFFFFu;
    subDevice &= 0xFFFFu;
    revision &= 0xFFu;
    return okV && okD;
}

bool CleanRoomDiag::CheckTargetOSBuild() const {
    OSObject *rawProp = getProperty("TargetMacOSBuild");
    OSString *expectedStr = OSDynamicCast(OSString, rawProp);
    if (!expectedStr) {
        IOLog("CleanRoomDiag: ABORT - TargetMacOSBuild missing from Info.plist\n");
        return false;
    }
    const char *expected = expectedStr->getCStringNoCopy();
    if (!expected || !expected[0] || strncmp(expected, "SET_", 4) == 0) {
        IOLog("CleanRoomDiag: ABORT - TargetMacOSBuild is not configured\n");
        return false;
    }

    char current[64] = {0};
    size_t len = sizeof(current);
    if (sysctlbyname("kern.osversion", current, &len, nullptr, 0) != 0 || len == 0) {
        IOLog("CleanRoomDiag: ABORT - unable to read kern.osversion\n");
        return false;
    }
    bool match = (strncmp(current, expected, sizeof(current)) == 0);
    if (!match) {
        IOLog("CleanRoomDiag: ABORT - macOS build mismatch: current=%s expected=%s\n", current, expected);
    }
    return match;
}

IOService *CleanRoomDiag::probe(IOService *provider, SInt32 *score) {
    if (score) *score = 0; // zero priority: never compete with or displace Apple/vendor drivers

    uint32_t vendor = 0, device = 0, subVendor = 0, subDevice = 0, revision = 0;
    if (!CheckProviderIdentity(provider, vendor, device, subVendor, subDevice, revision)) {
        return nullptr;
    }

    const uint32_t wildcard = 0xFFFFFFFFu;
    uint32_t wantVendor = GetNumberProp(this, "TargetPciVendor", wildcard);
    uint32_t wantDevice = GetNumberProp(this, "TargetPciDevice", wildcard);
    uint32_t wantSV = GetNumberProp(this, "TargetSubsysVendor", wildcard);
    uint32_t wantSD = GetNumberProp(this, "TargetSubsysDevice", wildcard);
    uint32_t wantRev = GetNumberProp(this, "TargetRevision", wildcard);

    if (wantVendor != wildcard && vendor != wantVendor) return nullptr;
    if (wantDevice != wildcard && device != wantDevice) return nullptr;
    if (wantSV != wildcard && subVendor != wantSV) return nullptr;
    if (wantSD != wildcard && subDevice != wantSD) return nullptr;
    if (wantRev != wildcard && revision != wantRev) return nullptr;

    if (!CheckTargetOSBuild()) return nullptr;

    IOLog("CleanRoomDiag: probe matched candidate PCI %04x:%04x subsys %04x:%04x rev %02x (passive)\n",
          vendor, device, subVendor, subDevice, revision);
    return IOService::probe(provider, score);
}

bool CleanRoomDiag::start(IOService *provider) {
    if (!CheckTargetOSBuild()) return false;

    uint32_t vendor = 0, device = 0, subVendor = 0, subDevice = 0, revision = 0;
    if (!CheckProviderIdentity(provider, vendor, device, subVendor, subDevice, revision)) return false;

    const uint32_t wildcard = 0xFFFFFFFFu;
    if (GetNumberProp(this, "TargetPciVendor", wildcard) != wildcard &&
        vendor != GetNumberProp(this, "TargetPciVendor", wildcard)) return false;
    if (GetNumberProp(this, "TargetPciDevice", wildcard) != wildcard &&
        device != GetNumberProp(this, "TargetPciDevice", wildcard)) return false;

    if (!IOService::start(provider)) return false;

    OSNumber *v = OSNumber::withNumber(vendor, 32);
    OSNumber *d = OSNumber::withNumber(device, 32);
    OSNumber *sv = OSNumber::withNumber(subVendor, 32);
    OSNumber *sd = OSNumber::withNumber(subDevice, 32);
    OSNumber *rv = OSNumber::withNumber(revision, 32);
    if (v) { setProperty("ObservedPciVendorId", v); v->release(); }
    if (d) { setProperty("ObservedPciDeviceId", d); d->release(); }
    if (sv) { setProperty("ObservedSubsysVendorId", sv); sv->release(); }
    if (sd) { setProperty("ObservedSubsysDeviceId", sd); sd->release(); }
    if (rv) { setProperty("ObservedRevisionId", rv); rv->release(); }
    setProperty("CleanRoomDiagMode", "PassiveNoOpenNoMMIO");

    IOLog("CleanRoomDiag: START OK - passive observation only (provider not opened, 0 registers written) PCI=%04x:%04x subsys=%04x:%04x rev=%02x\n",
          vendor, device, subVendor, subDevice, revision);
    registerService();
    return true;
}

void CleanRoomDiag::stop(IOService *provider) {
    IOLog("CleanRoomDiag: stop (passive node detached)\n");
    IOService::stop(provider);
}
