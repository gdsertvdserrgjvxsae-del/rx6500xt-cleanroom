// BTProbe.hpp - Passive boot-stage observer kext v5 (clean-room, public IOKit KPI only).
#pragma once

#include <IOKit/IOService.h>

class IOWorkLoop;
class IOTimerEventSource;

class BTProbe : public IOService {
    OSDeclareDefaultStructors(BTProbe)

private:
    IOWorkLoop *wlBeat;
    IOTimerEventSource *timerBeat;
    IOWorkLoop *wlWalk;
    IOTimerEventSource *timerWalk;
    uint32_t tickCount;

    static void beatTimerCallback(OSObject *owner, IOTimerEventSource *sender);
    static void walkTimerCallback(OSObject *owner, IOTimerEventSource *sender);
    void beatSample();

public:
    bool init(OSDictionary *dictionary = nullptr) override;
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
};
