// BTProbe.hpp - Passive boot-stage observer kext (clean-room, public IOKit KPI only).
#pragma once

#include <IOKit/IOService.h>

class IOWorkLoop;
class IOTimerEventSource;

class BTProbe : public IOService {
    OSDeclareDefaultStructors(BTProbe)

private:
    IOWorkLoop *wl;
    IOTimerEventSource *timer;
    uint32_t tickCount;

    static void timerCallback(OSObject *owner, IOTimerEventSource *sender);
    void sample();

public:
    bool init(OSDictionary *dictionary = nullptr) override;
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
};
