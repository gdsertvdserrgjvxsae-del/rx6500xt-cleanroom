// BTProbe.hpp - Passive boot-stage observer kext v3 (clean-room, public IOKit KPI only).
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
    uint32_t notifMask;

    static void timerCallback(OSObject *owner, IOTimerEventSource *sender);
    static bool pubCallback(void *target, void *refCon, IOService *newService, IONotifier *notifier);
    static bool matCallback(void *target, void *refCon, IOService *newService, IONotifier *notifier);
    void sample();

public:
    bool init(OSDictionary *dictionary = nullptr) override;
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
};
