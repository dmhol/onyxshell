// Системні сповіщення для оверлея (служба ovln:rcv — їх отримує саме системний оверлей).
// Написано з нуля за описом команд на switchbrew (PSC services): IReceiverService 0 = OpenReceiver;
// IReceiver 0 = AddSource(SourceName 0x10), 2 = GetReceiveEventHandle, 3 = Receive(RawMessage 0x80).
// RawMessage: tag u32 @0, розмір даних u32 @4, дані 0x78 @8. Відомі теги (за спостереженнями інших проєктів):
// 1000 — кнопки гучності, 3001 — стан заряджання, 3002 — низький заряд, 8001/8003 — знімок не вдався,
// 8004 — знімок збережено, 8100 — відео збережено, 8102 — відео не вдалося.
#pragma once
#include <switch.h>
#include <cstring>

namespace ovln {
struct RawMessage { u32 tag; u32 size; u8 data[0x78]; };
static_assert(sizeof(RawMessage) == 0x80);

inline Service g_srv, g_rcv;
inline Event g_ev;
inline bool g_ok = false;

inline Result init() {
    Result rc = smGetService(&g_srv, "ovln:rcv");
    if (R_FAILED(rc)) return rc;
    rc = serviceDispatch(&g_srv, 0, .out_num_objects = 1, .out_objects = &g_rcv);     // OpenReceiver
    if (R_FAILED(rc)) { serviceClose(&g_srv); return rc; }
    struct { char name[0x10]; } src{};
    strcpy(src.name, "overlay");                                                       // джерело системних сповіщень
    rc = serviceDispatchIn(&g_rcv, 0, src);                                            // AddSource
    Handle h = INVALID_HANDLE;
    if (R_SUCCEEDED(rc))
        rc = serviceDispatch(&g_rcv, 2, .out_handle_attrs = { SfOutHandleAttr_HipcCopy }, .out_handles = &h);   // GetReceiveEventHandle
    if (R_SUCCEEDED(rc)) { eventLoadRemote(&g_ev, h, true); g_ok = true; }
    else { serviceClose(&g_rcv); serviceClose(&g_srv); }
    return rc;
}

// Наступне сповіщення, якщо є. Черги треба вичитувати завжди: відправники не мають чекати на повну чергу.
inline bool next(RawMessage& m) {
    if (!g_ok) return false;
    memset(&m, 0, sizeof m);
    return R_SUCCEEDED(serviceDispatchOut(&g_rcv, 3, m));                              // Receive
}

inline Event* event() { return g_ok ? &g_ev : nullptr; }
inline bool pending() { return g_ok && R_SUCCEEDED(eventWait(&g_ev, 0)); }

inline void exit() {
    if (!g_ok) return;
    eventClose(&g_ev);
    serviceClose(&g_rcv);
    serviceClose(&g_srv);
    g_ok = false;
}
}  // namespace ovln
