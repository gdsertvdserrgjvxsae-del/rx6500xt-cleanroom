#include "BTProbe.hpp"
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IORegistryEntry.h>
#include <libkern/libkern.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSSymbol.h>
#include <mach/kmod.h>

extern "C" int printf(const char *format, ...);
extern "C" int strcmp(const char *s1, const char *s2);

extern "C" {
static kern_return_t BTProbeKmodStart(kmod_info_t *, void *) { return KERN_SUCCESS; }
static kern_return_t BTProbeKmodStop(kmod_info_t *, void *) { return KERN_SUCCESS; }

__attribute__((used))
kmod_info_t kmod_info = {
    0, KMOD_INFO_VERSION, static_cast<uint32_t>(-1),
    "local.cleanroom.btprobe", "0.5.0", -1, 0, 0, 0, 0,
    BTProbeKmodStart, BTProbeKmodStop
};
}

// 10 tracked class groups (superclass-chain matched).
static const char *kClassNames[10] = {
    "VirtualSMC",               // 0 v
    "AppleSMC",                 // 1 a
    "Dont_Steal_Mac_OS_X",      // 2 d
    "IOPCIBridge",              // 3 b
    "VirtualSMCProvider",       // 4 P
    "AppleACPIPlatformExpert",  // 5 x
    "IOPCIDevice",              // 6 p
    "AppleACPICPU",             // 7 c
    "IOACPIPlatformDevice",     // 8 z
    "IOPlatformExpertDevice"    // 9 D
};

#define HIST_MAX 24
#define HIST_LINES 12
#define VISIT_MAX 1024

struct SnapData {
    uint32_t walkDone;
    uint32_t walkStart;
    uint32_t totalNodes;
    uint32_t rootKids;
    uint32_t xKids;
    uint32_t reg[10];
    uint32_t cnt[10];
    uint32_t mc[4];   // VirtualSMC, AppleSMC, Dont_Steal_Mac_OS_X, AppleACPIPlatformExpert (control)
    uint32_t dState;
    uint32_t xState;
    char dProv[16];
    char xProv[16];
    uint32_t histLines;
    char hist[HIST_LINES][50];
};

static volatile uint32_t gSeq = 0;
static volatile SnapData gSnap;

// Walk-thread-only scratch (single writer).
static IORegistryEntry *sVisited[VISIT_MAX];
static uint32_t sVisitedNum = 0;
static SnapData sNext;
static char sUName[HIST_MAX][18];
static uint32_t sUCnt[HIST_MAX];
static uint32_t sUNum = 0;

static uint32_t strLen(const char *s) {
    uint32_t n = 0;
    if (!s) return 0;
    while (s[n] != '\0' && n < 64) n++;
    return n;
}

static void copyStr16(char *dst, const char *src) {
    uint32_t i = 0;
    if (src) {
        for (; i < 15 && src[i] != '\0'; i++) dst[i] = src[i];
    }
    dst[i] = '\0';
}

static bool sameName16(const char *a, const char *b) {
    if (!a || !b) return false;
    for (uint32_t i = 0; i < 16; i++) {
        if (a[i] != b[i]) return false;
        if (a[i] == '\0') return true;
    }
    return true;
}

static uint32_t hasMeta(const char *name) {
    auto sym = OSSymbol::withCString(name);
    if (sym == nullptr) return 0;
    const OSMetaClass *mc = OSMetaClass::getMetaClassWithName(sym);
    return mc ? 1u : 0u;
}

static uint32_t countDirectChildren(IORegistryEntry *entry) {
    uint32_t n = 0;
    OSIterator *it = entry->getChildIterator(gIOServicePlane);
    if (!it) return 0;
    while (it->getNextObject() != nullptr) n++;
    it->release();
    return n;
}

static bool seenBefore(IORegistryEntry *e) {
    for (uint32_t i = 0; i < sVisitedNum; i++) {
        if (sVisited[i] == e) return true;
    }
    return false;
}

static void visitNode(IORegistryEntry *entry, uint32_t depth) {
    if (!entry || depth > 24 || sVisitedNum >= VISIT_MAX) return;
    if (seenBefore(entry)) return;
    sVisited[sVisitedNum++] = entry;

    sNext.totalNodes++;

    IOService *svc = OSDynamicCast(IOService, entry);
    uint32_t st = svc ? svc->getState() : 0u;
    bool isReg = (st & 0x02) != 0;

    // Exact class histogram (unique exact class names, up to HIST_MAX).
    const OSMetaClass *mc = entry->getMetaClass();
    const char *exactName = mc ? mc->getClassName() : nullptr;
    if (exactName && depth > 0) {
        uint32_t found = HIST_MAX;
        for (uint32_t i = 0; i < sUNum; i++) {
            if (sameName16(sUName[i], exactName)) { found = i; break; }
        }
        if (found < sUNum) {
            sUCnt[found]++;
        } else if (sUNum < HIST_MAX) {
            uint32_t j = 0;
            for (; j < 16 && exactName[j] != '\0'; j++) sUName[sUNum][j] = exactName[j];
            sUName[sUNum][j] = '\0';
            sUCnt[sUNum] = 1;
            sUNum++;
        }
    }

    // Superclass-chain tracking for the 10 groups.
    bool matchedD = false, matchedX = false;
    int dMC = 0;
    for (mc = entry->getMetaClass(); mc != nullptr && dMC < 16; mc = mc->getSuperClass(), dMC++) {
        const char *cn = mc->getClassName();
        if (!cn) continue;
        for (int i = 0; i < 10; i++) {
            if (strcmp(cn, kClassNames[i]) == 0) {
                sNext.cnt[i]++;
                if (isReg) sNext.reg[i]++;
                if (i == 2) matchedD = true;
                if (i == 5) matchedX = true;
            }
        }
    }

    if (matchedD && sNext.dState == 0xFFFFFFFFu) {
        sNext.dState = st;
        IOService *p = svc ? svc->getProvider() : nullptr;
        const char *pc = (p && p->getMetaClass()) ? p->getMetaClass()->getClassName() : "?";
        copyStr16(sNext.dProv, pc);
    }
    if (matchedX && sNext.xState == 0xFFFFFFFFu) {
        sNext.xState = st;
        IOService *p = svc ? svc->getProvider() : nullptr;
        const char *pc = (p && p->getMetaClass()) ? p->getMetaClass()->getClassName() : "?";
        copyStr16(sNext.xProv, pc);
        sNext.xKids = countDirectChildren(entry);
    }

    // Recurse via simple child iterator (borrowed pointers, release only iterator).
    OSIterator *it = entry->getChildIterator(gIOServicePlane);
    if (!it) return;
    IORegistryEntry *child = nullptr;
    while ((child = (IORegistryEntry *)it->getNextObject()) != nullptr) {
        visitNode(child, depth + 1);
    }
    it->release();
}

static void formatHistLines() {
    sNext.histLines = (sUNum + 1) / 2;
    if (sNext.histLines > HIST_LINES) sNext.histLines = HIST_LINES;
    for (uint32_t r = 0; r < sNext.histLines; r++) {
        char *dst = sNext.hist[r];
        uint32_t pos = 0;
        const char *pfx = "BT5C ";
        for (uint32_t k = 0; k < 5; k++) dst[pos++] = pfx[k];
        for (uint32_t col = 0; col < 2; col++) {
            uint32_t idx = r * 2 + col;
            if (idx >= sUNum) break;
            if (col == 1) dst[pos++] = ' ';
            const char *nm = sUName[idx];
            for (uint32_t k = 0; k < 14 && nm[k] != '\0' && pos < 46; k++) dst[pos++] = nm[k];
            dst[pos++] = ':';
            uint32_t v = sUCnt[idx];
            char tmp[8];
            uint32_t tn = 0;
            if (v == 0) tmp[tn++] = '0';
            while (v > 0 && tn < 7) { tmp[tn++] = (char)('0' + (v % 10)); v /= 10; }
            while (tn > 0 && pos < 48) dst[pos++] = tmp[--tn];
        }
        dst[pos] = '\0';
    }
}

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

    uint32_t savedDone = gSnap.walkDone;
    SnapData fresh;
    for (uint32_t i = 0; i < sizeof(SnapData); i++) ((char *)&fresh)[i] = 0;
    sNext = fresh;
    sNext.dState = 0xFFFFFFFFu;
    sNext.xState = 0xFFFFFFFFu;
    sNext.dProv[0] = '\0';
    sNext.xProv[0] = '\0';
    sVisitedNum = 0;
    sUNum = 0;

    sNext.mc[0] = hasMeta("VirtualSMC");
    sNext.mc[1] = hasMeta("AppleSMC");
    sNext.mc[2] = hasMeta("Dont_Steal_Mac_OS_X");
    sNext.mc[3] = hasMeta("AppleACPIPlatformExpert"); // positive control

    IORegistryEntry *root = IORegistryEntry::getRegistryRoot();
    if (root) {
        sNext.rootKids = countDirectChildren(root);
        sVisitedNum = 0;
        visitNode(root, 0);
        sNext.totalNodes = sNext.totalNodes > 0 ? sNext.totalNodes - 1 : 0; // exclude Root itself
        sNext.histLines = 0;
        // Root itself was added to histogram too; leave histogram as-is (informational).
        formatHistLines();
    }

    __sync_synchronize();
    gSeq = gSeq + 1;
    __sync_synchronize();
    sNext.walkDone = savedDone + 1;
    sNext.walkStart = gSnap.walkStart;
    for (uint32_t i = 0; i < sizeof(SnapData); i++) ((volatile char *)&gSnap)[i] = ((const char *)&sNext)[i];
    __sync_synchronize();
    gSeq = gSeq + 1;
    __sync_synchronize();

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
    uint32_t s0, s1;
    SnapData local;
    int tries = 0;
    do {
        s0 = gSeq;
        __sync_synchronize();
        for (uint32_t i = 0; i < sizeof(SnapData); i++) ((char *)&local)[i] = ((const char *)&gSnap)[i];
        __sync_synchronize();
        s1 = gSeq;
        if (s0 == s1 && (s0 & 1) == 0) break;
    } while (++tries < 4);

    printf("\nBT5 t=%u w=%u/%u n=%u k=%u\n",
           tickCount, local.walkDone, local.walkStart, local.totalNodes, local.rootKids);
    printf("BT5 MC v=%u a=%u d=%u x=%u\n",
           local.mc[0], local.mc[1], local.mc[2], local.mc[3]);
    printf("BT5 v=%u/%u a=%u/%u d=%u/%u\n",
           local.reg[0], local.cnt[0], local.reg[1], local.cnt[1], local.reg[2], local.cnt[2]);
    printf("BT5 x=%u/%u D=%u/%u P=%u/%u z=%u/%u\n",
           local.reg[5], local.cnt[5], local.reg[9], local.cnt[9],
           local.reg[4], local.cnt[4], local.reg[8], local.cnt[8]);
    printf("BT5 c=%u/%u b=%u/%u p=%u/%u xk=%u\n",
           local.reg[7], local.cnt[7], local.reg[3], local.cnt[3], local.reg[6], local.cnt[6], local.xKids);
    printf("BT5 ds=%x dp=%s\n", local.dState, local.dProv);
    printf("BT5 xs=%x xp=%s\n", local.xState, local.xProv);
    for (uint32_t r = 0; r < local.histLines && r < HIST_LINES; r++) {
        printf("%s\n", local.hist[r]);
    }
}

bool BTProbe::start(IOService *provider) {
    printf("\n=== BTPROBE v5 STARTED OK ===\n");
    if (!IOService::start(provider)) {
        printf("BTP5: super::start failed\n");
        return false;
    }
    registerService();

    for (uint32_t i = 0; i < sizeof(SnapData); i++) ((volatile char *)&gSnap)[i] = 0;

    wlBeat = IOWorkLoop::workLoop();
    timerBeat = IOTimerEventSource::timerEventSource(
        kIOTimerEventSourceOptionsPriorityWorkLoop, this, &BTProbe::beatTimerCallback);
    if (wlBeat && timerBeat) {
        wlBeat->addEventSource(timerBeat);
        timerBeat->setTimeoutMS(2000);
    }

    wlWalk = IOWorkLoop::workLoop();
    timerWalk = IOTimerEventSource::timerEventSource(
        kIOTimerEventSourceOptionsPriorityWorkLoop, this, &BTProbe::walkTimerCallback);
    if (wlWalk && timerWalk) {
        wlWalk->addEventSource(timerWalk);
        timerWalk->setTimeoutMS(500);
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
