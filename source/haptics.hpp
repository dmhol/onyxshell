#pragma once
// Вібрація onyxshell і onyxoverlay — один код на обидва, щоб відчуття було однаковим.
// tick — рух вибору (ледь відчутний м'який «тік»), press — натискання; update — щокадру, гасить імпульс.
#include <switch.h>

namespace haptics {
inline HidVibrationDeviceHandle vhHand[2], vhDual[2], vhFull[1];
inline bool vInit = false;
inline u64 vStopAt = 0;
inline int vActive = 0;   // 0 — нічого, 1 — handheld, 2 — dual, 3 — full

inline void vSend(int which, HidVibrationValue val) {
    HidVibrationValue v[2] = { val, val };
    if (which == 1) hidSendVibrationValues(vhHand, v, 2);
    if (which == 2) hidSendVibrationValues(vhDual, v, 2);
    if (which == 3) hidSendVibrationValues(vhFull, v, 1);
}

inline int vTarget() {
    if (!vInit) {
        hidInitializeVibrationDevices(vhHand, 2, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld);
        hidInitializeVibrationDevices(vhDual, 2, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyDual);
        hidInitializeVibrationDevices(vhFull, 1, HidNpadIdType_No1, HidNpadStyleTag_NpadFullKey);
        vInit = true;
    }
    u32 st = hidGetNpadStyleSet(HidNpadIdType_No1);
    return (hidGetNpadStyleSet(HidNpadIdType_Handheld) & HidNpadStyleTag_NpadHandheld) ? 1
         : (st & HidNpadStyleTag_NpadJoyDual) ? 2 : (st & HidNpadStyleTag_NpadFullKey) ? 3 : 0;
}

inline void vPulse(HidVibrationValue v, u64 ns) {
    int which = vTarget();
    if (!which) return;
    vSend(which, v);
    vActive = which;
    vStopAt = armGetSystemTick() + armNsToTicks(ns);
}

inline void tick()   { vPulse({ 0.14f, 150.f, 0.08f, 300.f }, 12000000ULL); }
inline void press()  { vPulse({ 0.30f, 110.f, 0.12f, 220.f }, 20000000ULL); }
inline void update() {
    if (vActive && armGetSystemTick() >= vStopAt) { vSend(vActive, { 0.f, 160.f, 0.f, 320.f }); vActive = 0; }
}
}  // namespace haptics
