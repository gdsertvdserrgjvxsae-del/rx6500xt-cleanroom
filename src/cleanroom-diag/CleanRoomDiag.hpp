// CleanRoomDiag.hpp
// Clean-room passive IOKit diagnostic node for RX 6500 XT (Navi 24 / Beige Goby).
// Written from public IOKit headers and documentation only; no NootRX/NootedRed code.
// PASSIVE ONLY: never opens the provider, never maps MMIO, never writes PCI config,
// never loads firmware, never touches SMU registers.

#pragma once

#include <IOKit/IOService.h>

class CleanRoomDiag : public IOService {
    OSDeclareDefaultStructors(CleanRoomDiag)

private:
    bool CheckProviderIdentity(IOService *provider, uint32_t &vendor, uint32_t &device,
                               uint32_t &subVendor, uint32_t &subDevice, uint32_t &revision) const;
    bool CheckTargetOSBuild() const;

public:
    bool init(OSDictionary *dictionary = nullptr) override;
    IOService *probe(IOService *provider, SInt32 *score) override;
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
};
