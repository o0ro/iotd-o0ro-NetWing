/*
 * NetWing - multiplayer (co-op) mod for "The I of the Dragon"
 * v0.1: revives the game's built-in DirectPlay 8 co-op layer.
 *
 * Loading: the EXE import "MSVFW32.dll" is renamed in place to "netwing.dll".
 *          The game imports only ordinal 2 from it; we forward that ordinal
 *          to the real msvfw32.dll from the system directory.
 *
 * Runtime patches (memory only, original bytes are verified first):
 *   0x46C9B8  call 0x46ECB0 (main loop frame)  -> heartbeat for the watchdog
 *   0x4BF5EB  SetClientInfo push args (SYNC)   -> async (flags 0, handle ptr)
 *   0x4BDE40  client disconnect prologue       -> own version: return queued
 *             receive buffers first, then CancelAsync/Close/Release in a
 *             worker thread so the main thread never blocks
 *
 * Watchdog: if the main thread stops producing frames for N seconds, its
 * registers and the return addresses found on its stack are written to the log.
 */
typedef unsigned int DWORD;
typedef unsigned short WORD;
typedef unsigned char BYTE;
typedef int BOOL;
typedef void *HANDLE;
typedef void *HMODULE;
typedef const char *LPCSTR;
typedef unsigned short WCHAR;
typedef long HRESULT;
#define WINAPI __stdcall
#define NULL ((void *)0)

/* ---- kernel32 / user32 imports (import libs built from .def in build.sh) ---- */
__declspec(dllimport) HMODULE WINAPI LoadLibraryA(LPCSTR);
__declspec(dllimport) void *WINAPI GetProcAddress(HMODULE, LPCSTR);
__declspec(dllimport) DWORD WINAPI GetSystemDirectoryA(char *, DWORD);
__declspec(dllimport) DWORD WINAPI GetModuleFileNameA(HMODULE, char *, DWORD);
__declspec(dllimport) BOOL WINAPI GetModuleHandleExA(DWORD, LPCSTR, HMODULE *);
__declspec(dllimport) HMODULE WINAPI GetModuleHandleA(LPCSTR);
__declspec(dllimport) BOOL WINAPI VirtualProtect(void *, DWORD, DWORD, DWORD *);
__declspec(dllimport) DWORD WINAPI VirtualQuery(const void *, void *, DWORD);
__declspec(dllimport) HANDLE WINAPI CreateFileA(LPCSTR, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
__declspec(dllimport) BOOL WINAPI CreateDirectoryA(LPCSTR, void *);
__declspec(dllimport) BOOL WINAPI WriteFile(HANDLE, const void *, DWORD, DWORD *, void *);
__declspec(dllimport) BOOL WINAPI FlushFileBuffers(HANDLE);
__declspec(dllimport) BOOL WINAPI CloseHandle(HANDLE);
__declspec(dllimport) DWORD WINAPI GetPrivateProfileIntA(LPCSTR, LPCSTR, int, LPCSTR);
__declspec(dllimport) BOOL WINAPI WritePrivateProfileStringA(LPCSTR, LPCSTR, LPCSTR, LPCSTR);
__declspec(dllimport) HANDLE WINAPI CreateThread(void *, DWORD, DWORD(WINAPI *)(void *), void *, DWORD, DWORD *);
__declspec(dllimport) void WINAPI GetLocalTime(void *);
__declspec(dllimport) short WINAPI GetAsyncKeyState(int);
__declspec(dllimport) HANDLE WINAPI OpenThread(DWORD, BOOL, DWORD);
__declspec(dllimport) void WINAPI Sleep(DWORD);
__declspec(dllimport) DWORD WINAPI GetTickCount(void);
__declspec(dllimport) DWORD WINAPI SuspendThread(HANDLE);
__declspec(dllimport) DWORD WINAPI ResumeThread(HANDLE);
__declspec(dllimport) BOOL WINAPI GetThreadContext(HANDLE, void *);
__declspec(dllimport) HANDLE WINAPI GetCurrentThread(void);
__declspec(dllimport) HANDLE WINAPI GetCurrentProcess(void);
__declspec(dllimport) BOOL WINAPI DuplicateHandle(HANDLE, HANDLE, HANDLE, HANDLE *, DWORD, BOOL, DWORD);
__declspec(dllimport) void WINAPI InitializeCriticalSection(void *);
__declspec(dllimport) void WINAPI EnterCriticalSection(void *);
__declspec(dllimport) void WINAPI LeaveCriticalSection(void *);
__declspec(dllimport) BOOL WINAPI DisableThreadLibraryCalls(HMODULE);
__declspec(dllimport) DWORD WINAPI GetCurrentThreadId(void);
__declspec(dllimport) int __cdecl wsprintfA(char *, LPCSTR, ...);

#define NW_VERSION "0.17"

/* freestanding helpers (clang may emit calls to these) */
void *memset(void *d, int c, unsigned n) { BYTE *p = d; while (n--) *p++ = (BYTE)c; return d; }
void *memcpy(void *d, const void *s, unsigned n) { BYTE *p = d; const BYTE *q = s; while (n--) *p++ = *q++; return d; }

/* ---------------------------------------------------------------- config/log */
static char g_dir[260];          /* game dir with trailing backslash */
static char g_ini[300];
static HANDLE g_log = (HANDLE)-1;
static BYTE g_logcs[24];         /* CRITICAL_SECTION (24 bytes on x86) */

static int cfg(LPCSTR sec, LPCSTR key, int def) { return (int)GetPrivateProfileIntA(sec, key, def, g_ini); }

static unsigned slen(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }

static void logw(const char *s)
{
    DWORD w;
    if (g_log == (HANDLE)-1) return;
    EnterCriticalSection(g_logcs);
    WriteFile(g_log, s, slen(s), &w, NULL);
    FlushFileBuffers(g_log);
    LeaveCriticalSection(g_logcs);
}
#define LOGF(...) do { char _b[512]; wsprintfA(_b, __VA_ARGS__); logw(_b); } while (0)
static void nw_event(const char *s);

/* --------------------------------------------------------- forward ordinal 2 */
static void *g_msvfw_ord2;

__attribute__((naked)) void nw_msvfw_ord2(void)
{
    __asm__ volatile("jmp *%0" : : "m"(g_msvfw_ord2));
}

static void load_real_msvfw(void)
{
    char p[300];
    DWORD n = GetSystemDirectoryA(p, 260);
    HMODULE h;
    memcpy(p + n, "\\msvfw32.dll", 13);
    h = LoadLibraryA(p);
    if (h) g_msvfw_ord2 = GetProcAddress(h, (LPCSTR)2);
}

/* ------------------------------------------------------------------ patching */
static int patch(DWORD addr, const BYTE *old, const BYTE *neu, int n, const char *what)
{
    DWORD prot;
    BYTE *p = (BYTE *)addr;
    int i;
    for (i = 0; i < n; i++)
        if (p[i] != old[i]) { LOGF("patch %s @%08X: unexpected bytes, skipped\r\n", what, addr); return 0; }
    VirtualProtect(p, n, 0x40, &prot);
    for (i = 0; i < n; i++) p[i] = neu[i];
    VirtualProtect(p, n, prot, &prot);
    LOGF("patch %s @%08X ok\r\n", what, addr);
    return 1;
}

static int patch_call(DWORD site, DWORD expect_target, void *fn, const char *what)
{
    BYTE old[5], neu[5];
    DWORD rel = expect_target - (site + 5), nrel = (DWORD)fn - (site + 5);
    old[0] = 0xE8; memcpy(old + 1, &rel, 4);
    neu[0] = 0xE8; memcpy(neu + 1, &nrel, 4);
    return patch(site, old, neu, 5, what);
}

static int patch_jmp(DWORD site, const BYTE *old5, void *fn, const char *what)
{
    BYTE neu[5];
    DWORD rel = (DWORD)fn - (site + 5);
    neu[0] = 0xE9; memcpy(neu + 1, &rel, 4);
    return patch(site, old5, neu, 5, what);
}

/* ----------------------------------------------------- heartbeat + watchdog */
static volatile DWORD g_frames;
static HANDLE g_mainthread;

/* replaces "call 0x46ECB0" at 0x46C9B8; ecx (this) is passed through */
__attribute__((naked)) void nw_frame_stub(void)
{
    __asm__ volatile(
        "lock incl %0\n\t"
        "movl $0x46ECB0, %%eax\n\t"
        "jmp *%%eax\n\t"
        : "+m"(g_frames) : : "eax");
}

static void describe(DWORD a, char *out)
{
    HMODULE m = 0;
    char name[260];
    out[0] = 0;
    /* GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | UNCHANGED_REFCOUNT */
    if (GetModuleHandleExA(6, (LPCSTR)a, &m) && m) {
        unsigned i, s = 0;
        GetModuleFileNameA(m, name, 260);
        for (i = 0; name[i]; i++) if (name[i] == '\\') s = i + 1;
        wsprintfA(out, "%s+%X", name + s, a - (DWORD)m);
    }
}

static void dump_thread(HANDLE th, const char *label)
{
    __attribute__((aligned(16))) BYTE ctx[0x2CC];
    DWORD eip, esp, ebp, i, found = 0, n = 1024;
    char d[300];
    memset(ctx, 0, sizeof ctx);
    *(DWORD *)ctx = 0x10007; /* CONTEXT_FULL (x86) */
    if (SuspendThread(th) == (DWORD)-1) { logw("watchdog: SuspendThread failed\r\n"); return; }
    if (!GetThreadContext(th, ctx)) { ResumeThread(th); logw("watchdog: GetThreadContext failed\r\n"); return; }
    eip = *(DWORD *)(ctx + 0xB8); esp = *(DWORD *)(ctx + 0xC4); ebp = *(DWORD *)(ctx + 0xB4);
    describe(eip, d);
    LOGF("watchdog: %s hangs. EIP=%08X (%s) ESP=%08X EBP=%08X ECX=%08X ESI=%08X\r\n",
         label, eip, d, esp, ebp, *(DWORD *)(ctx + 0xAC), *(DWORD *)(ctx + 0xA0));
    /* scan the stack for values that point into loaded modules (return address candidates) */
    {   /* do not read past the committed stack region */
        DWORD mbi[7], lim;
        if (VirtualQuery((void *)esp, mbi, sizeof mbi)) {
            lim = (mbi[0] + mbi[3] - esp) / 4;
            if (lim < 1024) n = lim;
        } else n = 0;
    }
    for (i = 0; i < n && found < 48; i++) {
        DWORD v = ((DWORD *)esp)[i];
        if (v < 0x401000) continue;
        describe(v, d);
        if (!d[0]) continue;
        LOGF("  [esp+%03X] %08X %s\r\n", i * 4, v, d);
        found++;
    }
    ResumeThread(th);
}

/* ------------------------------------------- DirectPlay callback tracing (v0.3)
 * The game registers its DP8 message handlers with Initialize(ctx, cb, 0):
 * server 0x4C1B20 (push at 0x4C20A1), client 0x4C2B10 (push at 0x4C2F12).
 * We swap the pushed address for a wrapper that logs each message and tracks
 * how long the handler runs; the watchdog dumps a handler stuck > 2 s. */
typedef long (__stdcall *dp_cb)(void *, DWORD, void *);
typedef struct { volatile DWORD tid, start, id; const char *who; int reported; } CB_SLOT;
static CB_SLOT g_cbs[16];
static DWORD g_cbcount[2][0x20];

static const char *dpn_name(DWORD id)
{
    static const char *n[] = { "?", "ADD_PLAYER_TO_GROUP", "APPLICATION_DESC", "ASYNC_OP_COMPLETE",
        "CLIENT_INFO", "CONNECT_COMPLETE", "CREATE_GROUP", "CREATE_PLAYER", "DESTROY_GROUP",
        "DESTROY_PLAYER", "ENUM_HOSTS_QUERY", "ENUM_HOSTS_RESPONSE", "GROUP_INFO", "HOST_MIGRATE",
        "INDICATE_CONNECT", "INDICATED_CONNECT_ABORTED", "PEER_INFO", "RECEIVE",
        "REMOVE_PLAYER_FROM_GROUP", "RETURN_BUFFER", "SEND_COMPLETE", "SERVER_INFO",
        "TERMINATE_SESSION" };
    DWORD i = id - 0xFFFF0000;
    return i < sizeof n / sizeof *n ? n[i] : "?";
}

static void track_player(DWORD id, DWORD dpnid);
/* ------------------------------------------------ ready via own message (v0.5)
 * Tests showed the client's SetClientInfo packets reach the host's DP8
 * (guaranteed receive counter rises), but DP8 never indicates CLIENT_INFO, so
 * the host keeps reading ready=0 through GetClientInfo. Workaround: the client
 * also sends an 8-byte message "NWRD"+ready with Send; the host's callback
 * wrapper consumes it, stores ready per player id, marks the lobby list dirty
 * (server+0xA4) and patches the ready byte into GetClientInfo results
 * (server interface vtable slot 9, used by the list builder 0x4C2440). */
#define NW_MAGIC 0x4452574E            /* "NWRD" little endian */
#define NW_SEND_CTX ((void *)0x4E570001)
static volatile DWORD g_ready_id[8];
static volatile BYTE g_ready_val[8];
static long (__stdcall *g_gci_orig)(void *, DWORD, DWORD *, DWORD *, DWORD);

static long __stdcall nw_get_client_info(void *self, DWORD dpnid, DWORD *info, DWORD *size, DWORD flags)
{
    long hr = g_gci_orig(self, dpnid, info, size, flags);
    int k;
    if (hr == 0 && info && info[3] && info[4] >= 1)      /* pvData, dwDataSize */
        for (k = 0; k < 8; k++)
            if (g_ready_id[k] == dpnid) { *(BYTE *)info[3] = g_ready_val[k]; break; }
    return hr;
}

static void hook_get_client_info(void *srv)
{
    void **vt = *(void ***)srv;
    DWORD prot;
    if (vt[9] == (void *)nw_get_client_info) return;
    g_gci_orig = (long (__stdcall *)(void *, DWORD, DWORD *, DWORD *, DWORD))vt[9];
    VirtualProtect(&vt[9], 4, 0x04, &prot);
    vt[9] = (void *)nw_get_client_info;
    VirtualProtect(&vt[9], 4, prot, &prot);
    LOGF("hook DP8 server GetClientInfo (vtable %08X) ok\r\n", (DWORD)vt);
}

static void set_ready(DWORD dpnid, BYTE r)
{
    int k, f = -1;
    for (k = 0; k < 8; k++) { if (g_ready_id[k] == dpnid) { f = k; break; } if (f < 0 && !g_ready_id[k]) f = k; }
    if (f < 0) return;
    g_ready_val[f] = r; g_ready_id[f] = dpnid;
}

/* returns 1 if the message was ours and must not reach the game */
static int nw_own_message(int side, BYTE *ctx, DWORD id, DWORD *m, long *hr)
{
    if (!m) return 0;
    if (!side && id == 0xFFFF0011 && m[4] == 8 && m[3] && ((DWORD *)m[3])[0] == NW_MAGIC) {
        BYTE r = ((BYTE *)m[3])[4];
        set_ready(m[1], r);
        if (ctx) ctx[0xA4] = 1;                      /* rebuild + resend lobby list */
        LOGF("[server] NetWing ready=%u from %08X\r\n", r, m[1]);
        nw_event(r ? "SPIELER BEREIT" : "SPIELER NICHT BEREIT");
        *hr = 0;                                     /* DP8 frees the buffer */
        return 1;
    }
    if (!side && id == 0xFFFF0009) { int k; for (k = 0; k < 8; k++) if (g_ready_id[k] == m[1]) g_ready_id[k] = 0; }
    if (side && id == 0xFFFF0016) nw_event("VERBINDUNG ZUM HOST BEENDET");
    if (side && id == 0xFFFF0005) nw_event(m[3] ? "VERBINDEN FEHLGESCHLAGEN" : "MIT HOST VERBUNDEN");
    if (side && id == 0xFFFF0014 && m[2] == (DWORD)NW_SEND_CTX) { /* our SEND_COMPLETE */
        LOGF("[client] NetWing ready send complete hr %08X\r\n", m[3]);
        *hr = 0;
        return 1;
    }
    return 0;
}

static void nw_send_ready(void **iface, BYTE ready)
{
    DWORD msg[2], bd[2], h = 0;
    long hr;
    msg[0] = NW_MAGIC; msg[1] = ready;
    bd[0] = 8; bd[1] = (DWORD)msg;                   /* DPN_BUFFER_DESC; DP8 copies the data */
    hr = ((long (__stdcall *)(void *, DWORD *, DWORD, DWORD, void *, DWORD *, DWORD))
          ((void **)*iface)[8])(iface, bd, 1, 0, NW_SEND_CTX, &h, 0x8 /* GUARANTEED */);
    LOGF("[client] NetWing send ready=%u hr %08X\r\n", ready, hr);
}

static int g_tracenet;

static long trace_cb(int side, dp_cb orig, void *ctx, DWORD id, void *msg)
{
    const char *who = side ? "client" : "server";
    DWORD i = (id - 0xFFFF0000) & 0x1F, c = ++g_cbcount[side][i], t0 = GetTickCount(), k, dt;
    DWORD *m = (DWORD *)msg;
    CB_SLOT *s = 0;
    long hr;
    if (!side && m) track_player(id, m[1]);
    if (g_tracenet && (c <= 40 || c % 500 == 0)) {
        if (id == 0xFFFF0011 && m)        /* RECEIVE: sender, data, size */
            LOGF("[%s] RECEIVE #%u from %08X size %u type %u\r\n", who, c, m[1], m[4],
                 m[3] && m[4] ? *(BYTE *)m[3] : 0);
        else if ((id == 0xFFFF0003 || id == 0xFFFF0014) && m) /* ASYNC_OP/SEND_COMPLETE: hr at +0xC */
            LOGF("[%s] %s #%u op %08X hr %08X\r\n", who, dpn_name(id), c, m[1], m[3]);
        else
            LOGF("[%s] %s #%u (%08X) p1 %08X\r\n", who, dpn_name(id), c, id, m ? m[1] : 0);
    }
    for (k = 0; k < 16; k++)
        if (!g_cbs[k].tid && !__sync_val_compare_and_swap(&g_cbs[k].tid, 0, GetCurrentThreadId())) {
            s = &g_cbs[k]; s->start = t0; s->id = id; s->who = who; s->reported = 0; break;
        }
    if (!nw_own_message(side, (BYTE *)ctx, id, m, &hr)) hr = orig(ctx, id, msg);
    dt = GetTickCount() - t0;
    if (s) { if (s->reported) LOGF("[%s] %s handler returned after %u ms\r\n", who, dpn_name(id), dt); s->tid = 0; }
    if (dt > 200 && !(s && s->reported)) LOGF("[%s] %s handler took %u ms\r\n", who, dpn_name(id), dt);
    if (hr && id != 0xFFFF0011) LOGF("[%s] %s handler returned %08X\r\n", who, dpn_name(id), hr);
    return hr;
}

static long __stdcall nw_server_cb(void *ctx, DWORD id, void *msg) { return trace_cb(0, (dp_cb)0x4C1B20, ctx, id, msg); }
static long __stdcall nw_client_cb(void *ctx, DWORD id, void *msg) { return trace_cb(1, (dp_cb)0x4C2B10, ctx, id, msg); }

static void check_callbacks(void)
{
    DWORD k, now = GetTickCount();
    for (k = 0; k < 16; k++) {
        CB_SLOT *s = &g_cbs[k];
        DWORD tid = s->tid;
        if (tid && !s->reported && now - s->start > 2000) {
            HANDLE th = OpenThread(0x0002 | 0x0008, 0, tid); /* SUSPEND_RESUME | GET_CONTEXT */
            char l[96];
            s->reported = 1;
            wsprintfA(l, "%s DP handler %s (thread %u, %u ms)", s->who, dpn_name(s->id), tid, now - s->start);
            if (th) { dump_thread(th, l); CloseHandle(th); }
        }
    }
}

static void hook_callbacks(void)
{
    BYTE o[5], n[5];
    DWORD a;
    o[0] = n[0] = 0x68;
    a = 0x4C1B20; memcpy(o + 1, &a, 4); a = (DWORD)nw_server_cb; memcpy(n + 1, &a, 4);
    patch(0x4C20A1, o, n, 5, "DP server callback trace");
    a = 0x4C2B10; memcpy(o + 1, &a, 4); a = (DWORD)nw_client_cb; memcpy(n + 1, &a, 4);
    patch(0x4C2F12, o, n, 5, "DP client callback trace");
}

/* ------------------------------------------ DP8 connection statistics (v0.4)
 * CoCreateInstance is hooked through the EXE's IAT (0x61B344) to remember the
 * DP8 server/client interfaces. The watchdog thread then logs connection info
 * every 2 s (only when it changed): RTT, guaranteed packets sent/received,
 * retries, drops, send queue. Shows whether client->server packets get lost. */
typedef long (__stdcall *pfn_cci)(const void *, void *, DWORD, const void *, void **);
static pfn_cci g_cci;
static void *volatile g_srv_iface, *volatile g_cli_iface;
static volatile DWORD g_players[8];
static DWORD g_last[9][8];

static void keep(void *volatile *slot, void *obj)
{
    void *old = *slot;
    ((DWORD (__stdcall *)(void *))(*(void ***)obj)[1])(obj);   /* AddRef */
    *slot = obj;
    if (old) ((DWORD (__stdcall *)(void *))(*(void ***)old)[2])(old); /* Release */
}

static long __stdcall nw_cocreate(const void *clsid, void *outer, DWORD ctx, const void *iid, void **ppv)
{
    long hr = g_cci(clsid, outer, ctx, iid, ppv);
    if (hr == 0 && ppv && *ppv) {
        /* AddRef keeps the object alive for poll_stats after the game releases it */
        if (clsid == (const void *)0x62A284) { keep(&g_srv_iface, *ppv); hook_get_client_info(*ppv); LOGF("DP8 server interface %08X\r\n", (DWORD)*ppv); }
        if (clsid == (const void *)0x62A294) LOGF("DP8 client interface %08X\r\n", (DWORD)*ppv);
    }
    return hr;
}

static void track_player(DWORD id, DWORD dpnid)
{
    int k;
    if (id == 0xFFFF0007) { for (k = 0; k < 8; k++) if (!g_players[k]) { g_players[k] = dpnid; if (k) nw_event("SPIELER BEIGETRETEN"); break; } }
    if (id == 0xFFFF0009) { for (k = 0; k < 8; k++) if (g_players[k] == dpnid) { g_players[k] = 0; if (k) nw_event("SPIELER GETRENNT"); } }
}

static void log_conn(int slot, const char *who, DWORD dpnid, DWORD *ci, DWORD qmsgs, DWORD qbytes)
{
    /* DPN_CONNECTION_INFO: 1 rtt, 5 pktSentG, 7 pktSentNG, 9 pktRetried, 11 pktDropped,
       19 pktRecvG, 21 pktRecvNG, 22 msgsReceived */
    DWORD v[8] = { ci[1], ci[5], ci[9], ci[11], ci[19], ci[22], qmsgs, qbytes };
    int k, same = 1;
    for (k = 0; k < 8; k++) if (g_last[slot][k] != v[k]) same = 0;
    if (same) return;
    memcpy(g_last[slot], v, sizeof v);
    LOGF("[stats %s %08X] rtt %u sentG %u retried %u dropped %u recvG %u msgsRecv %u queue %u/%u B\r\n",
         who, dpnid, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
}

/* overlay state, filled by poll_stats (watchdog thread, every 500 ms) */
static volatile int g_ov_role;        /* 0 = no session, 1 = host, 2 = client */
static volatile DWORD g_ov_ping, g_ov_peers, g_ov_lost;

static void poll_stats(int dolog)
{
    DWORD ci[0x40], q1, q2, ping = 0, peers = 0, lost = 0;
    int role = 0;
    void **vt;
    int k;
    if (g_cli_iface) {
        long hr;
        static long lasthr = 1;
        vt = *(void ***)g_cli_iface;
        memset(ci, 0, sizeof ci); ci[0] = 0x5C; q1 = q2 = 0;
        hr = ((long (__stdcall *)(void *, DWORD *, DWORD))vt[20])(g_cli_iface, ci, 0);
        if (hr != lasthr) { lasthr = hr; LOGF("[stats] client GetConnectionInfo hr %08X\r\n", hr); }
        if (hr == 0) {
            role = 2; ping = ci[1]; peers = 1; lost = ci[9] + ci[11];
            ((long (__stdcall *)(void *, DWORD *, DWORD *, DWORD))vt[9])(g_cli_iface, &q1, &q2, 0);
            if (dolog) log_conn(8, "client", 0, ci, q1, q2);
        }
    }
    if (g_srv_iface) {
        vt = *(void ***)g_srv_iface;
        for (k = 0; k < 8; k++) {
            DWORD p = g_players[k];
            long hr;
            static int warned;
            if (!p) continue;
            memset(ci, 0, sizeof ci); ci[0] = 0x5C; q1 = q2 = 0;
            hr = ((long (__stdcall *)(void *, DWORD, DWORD *, DWORD))vt[32])(g_srv_iface, p, ci, 0);
            if (hr && !warned && p != g_players[0]) { warned = 1; LOGF("[stats] server GetConnectionInfo(%08X) hr %08X\r\n", p, hr); }
            if (hr == 0) {
                role = 1; peers++; if (ci[1] > ping) ping = ci[1]; lost += ci[9] + ci[11];
                ((long (__stdcall *)(void *, DWORD, DWORD *, DWORD *, DWORD))vt[6])(g_srv_iface, p, &q1, &q2, 0);
                if (dolog) log_conn(k, "server->", p, ci, q1, q2);
            }
        }
    }
    g_ov_ping = ping; g_ov_peers = peers; g_ov_lost = lost; g_ov_role = role;
}

/* ----------------------------------------------------------- overlay (v0.6)
 * embersight.dll draws the NetWing panel (nw_panel, registered with ES_Register):
 * line 1: role + ping (updated
 * twice a second). Below: event log of the other dragon, toggled with
 * [Overlay] EventKey (default 46 = Delete). Font: A-Z 0-9 . : - / % ( ) = < > , + * ! ? ' _ */
#define EV_MAX 6
static char g_ev[EV_MAX][64];
static int g_ev_n;
static BYTE g_evcs[24];
static int g_ov_on = 1, g_ev_on = 1, g_ev_key = 46;

static void nw_event(const char *s)
{
    char t[64];
    WORD st[8];
    int k;
    GetLocalTime(st);
    wsprintfA(t, "%02u:%02u:%02u %s", st[4], st[5], st[6], s);
    t[60] = 0;
    EnterCriticalSection(g_evcs);
    if (g_ev_n == EV_MAX) { for (k = 1; k < EV_MAX; k++) memcpy(g_ev[k - 1], g_ev[k], 64); g_ev_n--; }
    memcpy(g_ev[g_ev_n++], t, 64);
    LeaveCriticalSection(g_evcs);
    LOGF("event: %s\r\n", t);
}

/* ------------------------------------------------- game event decoding (v0.6)
 * Each DP message is one game message: [0] reliable flag, [1] type 2..0x12,
 * [2] sender seat, [3] target seat (0xFF = all), payload from +4. The game
 * dispatches it on the main thread via 0x4BEB40 (thiscall net, type, buf,
 * size, ret 0xC) from 0x4BF461 (server) and 0x4C1D84 (client); we hook both
 * calls, so entity lookups here are safe. Only actions of other players'
 * dragons are logged (entity seat = id>>28, unit [E+0xC4], colour U+0xE18). */
typedef char (__thiscall *pfn_recv)(void *, DWORD, BYTE *, DWORD);
typedef BYTE *(__thiscall *pfn_lookup)(void *, DWORD);

static int readable(const void *p, DWORD n)
{
    DWORD mbi[7];
    if ((DWORD)p < 0x10000 || !VirtualQuery(p, mbi, sizeof mbi)) return 0;
    if (mbi[4] != 0x1000 || (mbi[5] & 0x101)) return 0;   /* MEM_COMMIT, not NOACCESS/GUARD */
    return (DWORD)p + n <= mbi[0] + mbi[3];
}

/* colour of a player dragon (1 blue, 2 red, 3 black) or 0 */
static int dragon_colour(DWORD id)
{
    BYTE *app = *(BYTE **)0x65AF70, *em, *e, *u;
    DWORD c;
    if (!id || !readable(app + 0x50, 4)) return 0;
    em = *(BYTE **)(app + 0x50);
    if (!readable(em, 8)) return 0;
    e = ((pfn_lookup)0x442090)(em, id);
    if (!e || !readable(e + 0xC4, 4)) return 0;
    u = *(BYTE **)(e + 0xC4);
    if (!readable(u + 0xE18, 4)) return 0;
    c = *(DWORD *)(u + 0xE18);
    return c >= 1 && c <= 3 ? (int)c : 0;
}

/* v0.7: [Debug] TraceGame dumps the first 25 messages of the action types with
 * every dword offset that resolves to a player dragon, to find the real fields. */
static void trace_game(int own, DWORD type, BYTE *b, DWORD size)
{
    static BYTE cnt[0x20];
    static int on = -1;
    char l[400];
    DWORD o, n;
    if (on < 0) on = cfg("Debug", "TraceGame", 0);
    if (!on || type >= 0x20 || (type != 9 && type != 0xA && type != 0xC && type != 0xD && type != 0xE)) return;
    if (cnt[type] >= 25) return;
    cnt[type]++;
    n = wsprintfA(l, "[game] type %X seat %u->%u size %u own %d:", type, b[2], b[3], size, own);
    for (o = 4; o + 4 <= size && o < 0x50 && n < 330; o += 4) n += wsprintfA(l + n, " %08X", *(DWORD *)(b + o));
    for (o = 4; o + 4 <= size && o < 0x50 && n < 380; o += 4) {
        DWORD v = *(DWORD *)(b + o);
        int c = (v >> 28) < 8 && (v & 0x0FFFFFFF) ? dragon_colour(v) : 0;
        if (c) n += wsprintfA(l + n, " [+%X=dragon%d seat%u]", o, c, v >> 28);
    }
    l[n++] = '\r'; l[n++] = '\n'; l[n] = 0;
    logw(l);
}

/* v0.8: the log showed that all player dragons carry seat-0 ids (the host creates
 * them), so events are attributed to the SENDER seat of the message instead. */
static void seat_event(int seat, int kind, DWORD gap, const char *what)
{
    static DWORD last[4][8];
    char t[64];
    DWORD now = GetTickCount();
    if (seat < 0 || seat > 3) return;
    if (last[seat][kind] && now - last[seat][kind] < gap) return;   /* repeats every tick */
    last[seat][kind] = now;
    wsprintfA(t, "SPIELER %d %s", seat + 1, what);
    nw_event(t);
}

static void decode(BYTE *net, DWORD type, BYTE *b, DWORD size, int after)
{
    static const char *col[4] = { "GEGNER", "BLAU", "ROT", "SCHWARZ" };
    int own = readable(net + 8, 4) ? (int)*(DWORD *)(net + 8) : -1, s;
    char t[48];
    if (size < 4 || after) return;
    trace_game(own, type, b, size);
    s = b[2];
    if (s == own) return;                            /* only other players' actions */
    switch (type) {
    case 0x0A: seat_event(s, 0, 3000, "FEUERATEM / EFFEKT"); break;
    case 0x0E: seat_event(s, 1, 1500, "ZAUBER / GESCHOSS"); break;
    case 0x09: if (size >= 8) { wsprintfA(t, "TRIFFT %s", col[dragon_colour(*(DWORD *)(b + 4))]);
                                seat_event(s, 2, 1500, t); } break;
    case 0x0C: seat_event(s, 3, 5000, "TEILT XP"); break;
    case 0x11: { char n[32]; int k; for (k = 0; k < 31 && 4 + k < (int)size && b[4 + k]; k++) n[k] = b[4 + k]; n[k] = 0;
               wsprintfA(t, "GEBIETSWECHSEL %s", n); seat_event(s, 4, 0, t); } break;
    }
}

/* ------------------------------------------------------- shared crystals (v0.16)
 * The game credits a picked up crystal only to the dragon that took it: Unit::Update
 * calls Unit::AddMagicStone 0x424600 at 0x426AEB, over the net goes only the removal
 * of the crystal. We hook that call and tell the other players with a message of our
 * own type through the game's sender (net vtable +0x10: type, buf, size, reliable; it
 * fills the 4-byte header). The host relays seat 0xFF messages to the other clients;
 * a game without NetWing 0.16 ignores the unknown type (0x4BEB40 handles 2..0x12).
 * Only types 1 red, 2 green, 3 blue: type 4 (spell scroll) reads the picked up entity
 * from U+0xFB4 and would crash for the other players. Remote dragons have no unit, so
 * the hook sees only units of this game. Everything runs on the main thread. */
#define NW_T_CRYSTAL 0x4B
#define NW_CRY_MAGIC 0x534D574E        /* "NWMS" little endian */
static volatile int g_share = 1;       /* [Game] ShareCrystals */
static DWORD g_cry_id[16], g_cry_t[16], g_cry_n;
static DWORD g_cry_pend[4], g_cry_pend_t;

static BYTE *local_team(void)          /* player team of this game */
{
    BYTE *p = *(BYTE **)0x65AF70;
    if (!p || !(p = *(BYTE **)(p + 0x44)) || !(p = *(BYTE **)(p + 0x28))) return 0;
    return *(BYTE **)(p + 0x88);
}
static BYTE *local_unit(void)          /* own dragon */
{
    BYTE *t = local_team();
    return t ? ((BYTE *(__thiscall *)(void *))0x427C80)(t + 0x30) : 0;
}
static BYTE *net_session(void)         /* server or client object, 0 = no network game */
{
    BYTE *app = *(BYTE **)0x65AF70, **h;
    if (!app || !((char (__thiscall *)(void *))0x46A3C0)(app)) return 0;
    h = *(BYTE ***)(app + 0x18);
    return h[0] ? h[0] : h[1];
}
/* 1 = this crystal (entity id) was already counted here: two dragons can take the same
 * one before its removal arrives. Entries expire, ids may be used again later. */
static int crystal_seen(DWORD id)
{
    DWORD now = GetTickCount(), k;
    if (!id) return 0;
    for (k = 0; k < 16; k++) if (g_cry_id[k] == id && now - g_cry_t[k] < 30000) return 1;
    k = g_cry_n++ & 15;
    g_cry_id[k] = id; g_cry_t[k] = now;
    return 0;
}
/* replaces the call at 0x426AEB (thiscall unit, type; ret 4) */
static void __fastcall hk_addstone(BYTE *u, void *edx, DWORD type)
{
    BYTE *net = 0, *e;
    DWORD m[4], id;
    if (g_share && type >= 1 && type <= 3 && u == local_unit()) net = net_session();
    if (net) {
        e = *(BYTE **)(u + 0xFB4);
        id = e ? *(DWORD *)(e + 0xB4) : 0;
        if (crystal_seen(id)) { LOGF("crystal %u id %08X already counted\r\n", type, id); return; }
        m[0] = 0; m[1] = NW_CRY_MAGIC; m[2] = type; m[3] = id;
        ((char (__thiscall *)(void *, DWORD, void *, DWORD, DWORD))(*(void ***)net)[4])(net, NW_T_CRYSTAL, m, sizeof m, 1);
        LOGF("crystal %u id %08X sent\r\n", type, id);
    }
    ((void (__thiscall *)(void *, DWORD))0x424600)(u, type);
}
/* credit waiting crystals as soon as the own dragon exists (called for every message) */
static void crystal_flush(void)
{
    DWORD k;
    if (!g_cry_pend[1] && !g_cry_pend[2] && !g_cry_pend[3]) return;
    if (GetTickCount() - g_cry_pend_t > 60000) { memset(g_cry_pend, 0, sizeof g_cry_pend); return; }
    if (!local_unit()) return;
    for (k = 1; k <= 3; k++)
        while (g_cry_pend[k]) { g_cry_pend[k]--; ((void (__thiscall *)(void *, DWORD))0x429B80)(local_team(), k); }
}
/* 1 = message was a NetWing crystal message */
static int crystal_recv(DWORD type, BYTE *b, DWORD size)
{
    static const char *col[4] = { "", "ROT", "GRUEN", "BLAU" };
    DWORD *m = (DWORD *)b;
    char t[64];
    if (type != NW_T_CRYSTAL || size < 16 || m[1] != NW_CRY_MAGIC) return 0;
    if (!g_share || m[2] < 1 || m[2] > 3) return 1;
    if (crystal_seen(m[3])) { LOGF("crystal %u id %08X from seat %u already counted\r\n", m[2], m[3], b[2]); return 1; }
    LOGF("crystal %u id %08X from seat %u\r\n", m[2], m[3], b[2]);
    wsprintfA(t, "SPIELER %d KRISTALL %s", b[2] + 1, col[m[2]]);
    nw_event(t);
    g_cry_pend[m[2]]++; g_cry_pend_t = GetTickCount();
    return 1;
}

/* ------------------------------------------------- terrain changing spells (v0.17)
 * Spells cast on the ground (Force type IndirectlyExplosion) create their effect at
 * 0x41CC2F with net id 0 = "local only", so the terrain changed only for the caster.
 * With a real id (EntityTable::Place, own seat) Effect_Create 0x451B30 sends the effect
 * itself (message 0xE) and the host relays it. The receiver gets damage 0, the hits are
 * still dealt by the caster alone. Only effects with a Terramorph part (system type 8)
 * get an id. Same for sub-effects of an emitter (0x45E6BD, spell "Raise geysers").
 * The emitter has no net check: for the terrain effect of another player it would spawn
 * a second set of objects (Volcano) or its own geysers at other random places. Those come
 * from the caster over the net, so hk_emit skips them. Everything runs on the main thread. */
#define NW_FX_CREATE 0x451B30
#define NW_FX_EMIT 0x45DF50
static volatile int g_terra = 1;       /* [Game] SyncTerrain */

static BYTE *fx_def(int idx)           /* effect definition (.fir), 0 = none */
{
    BYTE *p = *(BYTE **)0x65AF70, *d;
    if (idx < 0 || !p || !(p = *(BYTE **)(p + 0x44)) || !(p = *(BYTE **)(p + 0xC)) || !(p = *(BYTE **)(p + 4))) return 0;
    if (idx >= *(int *)(p + 4)) return 0;
    d = (*(BYTE ***)(p + 0x10))[idx];
    if (d && !d[0]) ((void (__fastcall *)(void *))0x453720)(d);   /* loaded on first use, like the game does */
    return d;
}
static int fx_terra(BYTE *def)         /* 1 = the effect has a Terramorph part */
{
    int i, n = def ? *(int *)(def + 0x38) : 0;
    void **sys = def ? *(void ***)(def + 0x44) : 0;
    for (i = 0; i < n; i++)
        if (sys[i] && ((short (__thiscall *)(void *))(*(void ***)sys[i])[1])(sys[i]) == 8) return 1;
    return 0;
}
/* replaces the calls at 0x41CC2F and 0x45E6BD (stdcall, 13 args; id = net id) */
static void *__stdcall hk_ground_fx(void *pos, int idx, void *a3, void *a4, void *target, void *tpos, void *owner,
                                    DWORD id, DWORD a9, DWORD a10, DWORD a11, DWORD a12, DWORD a13)
{
    if (!id && g_terra && net_session() && fx_terra(fx_def(idx))) {
        id = ((DWORD (__thiscall *)(void *))0x442050)(*(void **)(*(BYTE **)0x65AF70 + 0x50));
        LOGF("terrain effect %d id %08X sent\r\n", idx, id);
    }
    return ((void *(__stdcall *)(void *, int, void *, void *, void *, void *, void *, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD))
            NW_FX_CREATE)(pos, idx, a3, a4, target, tpos, owner, id, a9, a10, a11, a12, a13);
}
/* replaces the call at 0x45E74A (thiscall emitter): +0x10 running effect (+4 definition,
 * +0x10 effect node, node +0x98 net id), +0xC system index, +0x1C emitted count */
static void __fastcall hk_emit(BYTE *em, void *edx)
{
    BYTE *net = net_session();
    if (net) {
        BYTE *fx = *(BYTE **)(em + 0x10), *def = *(BYTE **)(fx + 4), *sys;
        DWORD id = *(DWORD *)(*(BYTE **)(fx + 0x10) + 0x98);
        if (id && id >> 28 != *(DWORD *)(net + 8)) {           /* effect of another player */
            sys = (*(BYTE ***)(def + 0x44))[*(int *)(em + 0xC)];
            /* +0x4C length of ObjectName, +0x50 sub-effect */
            if (*(int *)(sys + 0x4C) ? fx_terra(def) : fx_terra(fx_def(*(int *)(sys + 0x50)))) { ++*(int *)(em + 0x1C); return; }
        }
    }
    ((void (__thiscall *)(void *))NW_FX_EMIT)(em);
}
/* log only: effect message of another player (+4 kind 0 = at a position, +0x2C effect, +0x48 id) */
static void terra_recv(DWORD type, BYTE *b, DWORD size)
{
    if (type == 0xE && size >= 0x50 && !*(DWORD *)(b + 4) && fx_terra(fx_def(*(int *)(b + 0x2C))))
        LOGF("terrain effect %d id %08X from seat %u\r\n", *(int *)(b + 0x2C), *(DWORD *)(b + 0x48), b[2]);
}

static char __fastcall nw_recv_server(BYTE *net, void *edx, DWORD type, BYTE *b, DWORD size)
{
    char r;
    if (crystal_recv(type, b, size)) { crystal_flush(); return 1; }
    crystal_flush();
    terra_recv(type, b, size);
    decode(net, type, b, size, 0);
    r = ((pfn_recv)0x4BEB40)(net, type, b, size);
    decode(net, type, b, size, 1);
    return r;
}

static void hook_receive(void)
{
    patch_call(0x4BF461, 0x4BEB40, (void *)nw_recv_server, "game receive (server)");
    patch_call(0x4C1D84, 0x4BEB40, (void *)nw_recv_server, "game receive (client)");
}


/* v0.12: panel in the shared overlay embersight.dll (embersight.h, export ES_Register).
 * EmberSight draws frame, header, drag handle (position in embersight.ini [Panels]) and
 * the mouse; NetWing only fills the rows. Without embersight.dll there is no panel.
 * Line 1: role + ping (updated twice a second), below the event log of the other
 * players. v0.13: the command centre is the NETWING window of the EmberSight hub (Insert). */
#include "embersight.h"
static void ini_put(const char *sec, const char *key, int v)
{
    char t[16];
    wsprintfA(t, "%d", v);
    WritePrivateProfileStringA(sec, key, t, g_ini);
}
static void nw_status(char *t, int en)
{
    if (g_ov_role == 1) wsprintfA(t, en ? "HOST  PLAYERS %u  PING %u MS" : "HOST  SPIELER %u  PING %u MS", g_ov_peers + 1, g_ov_ping);
    else wsprintfA(t, "CLIENT  PING %u MS", g_ov_ping);
    if (g_ov_lost) wsprintfA(t + slen(t), en ? "  LOST %u" : "  VERLUST %u", g_ov_lost);
}
/* v0.13: status display (always, in a session): role/ping + event log; no mouse */
static ES_SHOW g_es_show; static ES_GETSTATE g_es_get; static int g_menu_key = 0x75;   /* v0.14: EmberSight single mode, [Overlay] MenuKey (F6) */
static int __stdcall nw_panel(ES_UI *ui, void *user)
{
    static int down, mdown;
    int k;
    char t[128];
    if (g_es_show && g_es_get) {   /* v0.14: single mode ([Overlay] Mode=0 in embersight.ini): MenuKey opens/closes the command centre */
        ES_STATE st; memset(&st, 0, sizeof st); st.size = sizeof st; g_es_get(&st);
        k = !st.hubmode && (GetAsyncKeyState(g_menu_key) & 0x8000) != 0;
        if (k && !mdown) g_es_show("netwingmenu", -1);
        mdown = k;
    }
    if (!g_ov_on) return 0;
    k = (GetAsyncKeyState(g_ev_key) & 0x8000) != 0;   /* toggle on key press (edge) */
    if (k && !down) { g_ev_on = !g_ev_on; ini_put("Overlay", "EventLog", g_ev_on); }
    down = k;
    if (!g_ov_role) return 0;                          /* only in a session */
    nw_status(t, ui->en);
    ui->line(ui, t, 0xFFFFFFFF);
    if (g_ev_on) {
        EnterCriticalSection(g_evcs);
        for (k = 0; k < g_ev_n; k++) ui->line(ui, g_ev[k], 0);
        LeaveCriticalSection(g_evcs);
    }
    return ESP_SHOW;
}
/* v0.13: command centre = window of the EmberSight hub (Insert opens EmberSight, button NETWING) */
static int __stdcall nw_menu(ES_UI *ui, void *user)
{
    int en = ui->en, on;
    char t[128];
    ui->section(ui, en ? "SESSION" : "SITZUNG");
    if (g_ov_role) { nw_status(t, en); ui->line(ui, t, 0xFFFFFFFF); }
    else ui->line(ui, en ? "NO NETWORK SESSION" : "KEINE NETZWERK-SITZUNG", 0xFF909090);
    ui->gap(ui);
    ui->section(ui, en ? "DISPLAY" : "ANZEIGE");
    on = ui->toggle(ui, en ? "STATUS PANEL" : "STATUS-ANZEIGE", g_ov_on);
    if (on != g_ov_on) { g_ov_on = on; ini_put("Overlay", "Show", on); }
    on = ui->toggle(ui, en ? "EVENT LOG" : "EREIGNIS-LOG", g_ev_on);
    if (on != g_ev_on) { g_ev_on = on; ini_put("Overlay", "EventLog", on); }
    ui->gap(ui);
    ui->section(ui, en ? "GAME" : "SPIEL");
    on = ui->toggle(ui, en ? "SHARE CRYSTALS" : "KRISTALLE TEILEN", g_share);
    if (on != g_share) { g_share = on; ini_put("Game", "ShareCrystals", on); }
    on = ui->toggle(ui, en ? "SYNC TERRAIN SPELLS" : "GELAENDE-ZAUBER TEILEN", g_terra);
    if (on != g_terra) { g_terra = on; ini_put("Game", "SyncTerrain", on); }
    return ESP_SHOW;
}
static const ES_PANEL g_panel = { sizeof(ES_PANEL), "netwing", "NETWING", NW_VERSION, nw_panel, 0,
    0, 0, 0, 500, 0 };   /* status display, top centre */
static const ES_PANEL g_mpanel = { sizeof(ES_PANEL), "netwingmenu", "NETWING", NW_VERSION, nw_menu, 0,
    ESF_HUB, 34, 0, 500, 300 };
static DWORD WINAPI panel_reg(void *arg)   /* embersight.dll is an EXE import too; register after start */
{
    int i;
    for (i = 0; i < 30; i++) {
        HMODULE m = GetModuleHandleA("embersight.dll");
        ES_REGISTER reg = m ? (ES_REGISTER)GetProcAddress(m, "ES_Register") : 0;
        if (reg) { LOGF("EmberSight panels: ES_Register -> api %d\r\n", reg(&g_panel)); reg(&g_mpanel);
                   g_es_show = (ES_SHOW)GetProcAddress(m, "ES_Show"); g_es_get = (ES_GETSTATE)GetProcAddress(m, "ES_GetState"); return 0; }
        if (m) { logw("embersight.dll without ES_Register: no panel\r\n"); return 0; }
        Sleep(1000);
    }
    logw("embersight.dll not loaded (Mod Patcher: EmberSight off?): no panel\r\n");
    return 0;
}

static void hook_cocreate(void)
{
    void **iat = (void **)0x61B344;
    DWORD prot;
    if (!*iat) return;
    g_cci = (pfn_cci)*iat;
    VirtualProtect(iat, 4, 0x04, &prot);
    *iat = (void *)nw_cocreate;
    VirtualProtect(iat, 4, prot, &prot);
    logw("hook IAT CoCreateInstance @0061B344 ok\r\n");
}

static DWORD WINAPI watchdog(void *arg)
{
    int secs = cfg("Debug", "WatchdogSeconds", 5);
    DWORD last = g_frames, since = GetTickCount();
    int reported = 0;
    unsigned tick = 0;
    if (secs < 2) secs = 2;
    for (;;) {
        Sleep(500);
        check_callbacks();
        poll_stats(g_tracenet && ++tick % 4 == 0);
        if (g_frames != last) {
            if (reported) LOGF("watchdog: main thread running again after %u ms\r\n", GetTickCount() - since);
            last = g_frames; since = GetTickCount(); reported = 0;
            continue;
        }
        if (last == 0) continue; /* game loop not started yet */
        if (!reported && GetTickCount() - since > (DWORD)secs * 1000) {
            dump_thread(g_mainthread, "main thread");
            reported = 1;
        }
    }
    return 0;
}

/* ---------------------------------------------------- fix 1: async SetClientInfo
 * The game's 0x4BF590 (thiscall client, arg IDirectPlay8Client*, ret 4) sends
 * name (std::string client+0x58) and ready byte (client+0x74) with
 * SetClientInfo(SYNC), which froze the client. v0.1 only flipped it to async,
 * but all data lived on the stack (and the wide name was freed right away),
 * so the host never saw "ready". v0.2 replaces the whole function: data is
 * copied into static slots that stay valid until the async op completes. */
typedef struct { DWORD size, flags; WCHAR *name; void *data; DWORD datasize, playerflags; } DPN_PLAYER_INFO;
typedef struct { DPN_PLAYER_INFO info; WCHAR name[64]; BYTE ready; DWORD handle; } CI_SLOT;
static CI_SLOT g_ci[4];
static unsigned g_ci_next;

static void __fastcall nw_set_client_info(BYTE *client, void *edx, void **iface)
{
    CI_SLOT *s = &g_ci[g_ci_next++ & 3];
    BYTE *str = client + 0x58;                  /* Dinkumware std::string, SSO 16 */
    const char *src = (*(DWORD *)(str + 0x18) >= 16) ? *(const char **)(str + 4) : (const char *)(str + 4);
    DWORD len = *(DWORD *)(str + 0x14), i, connected = *(DWORD *)(client + 0x84) != 0;
    HRESULT hr;
    (void)edx;
    if (len > 63) len = 63;
    for (i = 0; i < len; i++) s->name[i] = (BYTE)src[i];
    s->name[len] = 0;
    s->ready = client[0x74];
    memset(&s->info, 0, sizeof s->info);
    s->info.size = sizeof s->info;
    s->info.flags = 3;                          /* DPNINFO_NAME | DPNINFO_DATA */
    s->info.name = s->name;
    s->info.data = &s->ready;
    s->info.datasize = 1;
    /* Before Connect the call is local and never blocked, so keep SYNC there. */
    hr = ((HRESULT (__stdcall *)(void *, DPN_PLAYER_INFO *, void *, DWORD *, DWORD))
          ((void **)*iface)[0x2C / 4])(iface, &s->info, NULL,
                                       connected ? &s->handle : NULL, connected ? 0 : 0x80000000);
    LOGF("SetClientInfo ready=%u %s hr=%08X\r\n", s->ready, connected ? "async" : "sync", hr);
    if (connected) {
        nw_send_ready(iface, s->ready);
        if (g_cli_iface != (void *)iface) keep(&g_cli_iface, iface); /* stats on the connected interface */
    }
}

static void fix_setclientinfo_async(void)
{
    static const BYTE old[5] = { 0x83, 0xEC, 0x38, 0x33, 0xC0 };
    patch_jmp(0x4BF590, old, (void *)nw_set_client_info, "SetClientInfo replacement");
}

/* ------------------------------------------------------ fix 2: client disconnect */
/* client object layout (see claude/analyse/multiplayer.md):
 *   +0x1C receive queue (ring: +4 array, +8 capacity, +0xC start), +0x2C count
 *   +0x30 CRITICAL_SECTION, +0x84 IDirectPlay8Client*            */
typedef long(WINAPI *pfn_cancel)(void *, DWORD, DWORD);
typedef long(WINAPI *pfn_close)(void *, DWORD);
typedef long(WINAPI *pfn_retbuf)(void *, DWORD, DWORD);
typedef DWORD(WINAPI *pfn_release)(void *);

static DWORD WINAPI closer(void *iface)
{
    void **vt = *(void ***)iface;
    long hr1 = ((pfn_cancel)vt[0x18 / 4])(iface, 0, 0x8000);
    long hr2 = ((pfn_close)vt[0x38 / 4])(iface, 0);
    ((pfn_release)vt[0x08 / 4])(iface);
    LOGF("disconnect: CancelAsync %08X, Close %08X, released\r\n", hr1, hr2);
    return 0;
}

static void __fastcall nw_client_disconnect(BYTE *self, void *edx_unused)
{
    void *iface = *(void **)(self + 0x84);
    BYTE *q = self + 0x1C;
    DWORD i, n;
    void (__thiscall *queue_clear)(void *) = (void (__thiscall *)(void *))0x4BD7A0;
    LOGF("disconnect: client %08X iface %08X queued %u\r\n", (DWORD)self, (DWORD)iface, *(DWORD *)(self + 0x2C));
    if (!iface) return;
    EnterCriticalSection(self + 0x30);
    n = *(DWORD *)(self + 0x2C);
    for (i = 0; i < n; i++) {
        DWORD start = *(DWORD *)(q + 0xC), cap = *(DWORD *)(q + 8), idx = start + i;
        BYTE *item;
        if (idx >= cap) idx -= cap;
        item = ((BYTE **)*(DWORD *)(q + 4))[idx];
        ((pfn_retbuf)(*(void ***)iface)[0x3C / 4])(iface, *(DWORD *)(item + 0x14), 0);
    }
    queue_clear(q);
    LeaveCriticalSection(self + 0x30);
    *(void **)(self + 0x84) = 0;
    CloseHandle(CreateThread(NULL, 0, closer, iface, 0, NULL));
}

/* The original is thiscall(ecx = client) without stack args and ends with a
 * plain ret, so a fastcall(ecx, edx) function is a drop-in replacement. */

/* ------------------------------------------------------------------ DllMain */
static void init(HMODULE self)
{
    unsigned i, s = 0;
    char p[300];
    GetModuleFileNameA(NULL, g_dir, 260);
    for (i = 0; g_dir[i]; i++) if (g_dir[i] == '\\') s = i + 1;
    g_dir[s] = 0;
    wsprintfA(g_ini, "%snetwing-mod\\netwing.ini", g_dir);
    InitializeCriticalSection(g_logcs);
    InitializeCriticalSection(g_evcs);
    g_ov_on = cfg("Overlay", "Show", 1); g_ev_on = cfg("Overlay", "EventLog", 1); g_ev_key = cfg("Overlay", "EventKey", 46); g_menu_key = cfg("Overlay", "MenuKey", 0x75);
    if (cfg("Debug", "Log", 1)) {
        wsprintfA(p, "%snetwing-mod", g_dir);
        CreateDirectoryA(p, NULL); /* folder may be missing on a fresh copy */
        /* v0.15: a second/third game on the same PC gets netwing-2.log / netwing-3.log */
        for (i = 1; i <= 3; i++) {
            if (i == 1) wsprintfA(p, "%snetwing-mod\\netwing.log", g_dir);
            else wsprintfA(p, "%snetwing-mod\\netwing-%u.log", g_dir, i);
            g_log = CreateFileA(p, 0x40000000, 1, NULL, 2, 0x80, NULL); /* GENERIC_WRITE, share read, CREATE_ALWAYS */
            if (g_log != (HANDLE)-1) break;
        }
    }
    LOGF("NetWing v%s loaded, main thread %u\r\n", NW_VERSION, GetCurrentThreadId());

    load_real_msvfw();
    LOGF("msvfw32 ordinal 2: %08X\r\n", (DWORD)g_msvfw_ord2);

    if (!cfg("General", "Enabled", 1)) { logw("disabled in netwing.ini\r\n"); return; }

    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainthread, 0, 0, 2 /* SAME_ACCESS */);
    if (cfg("Debug", "Watchdog", 1)) {
        patch_call(0x46C9B8, 0x46ECB0, nw_frame_stub, "frame heartbeat");
        CloseHandle(CreateThread(NULL, 0, watchdog, NULL, 0, NULL));
    }
    g_tracenet = cfg("Debug", "TraceNet", 0);
    hook_callbacks(); hook_cocreate();     /* always: Ready fix needs the callback wrappers */
    hook_receive();                        /* v0.16 always: shared crystals */
    g_share = cfg("Game", "ShareCrystals", 1);
    patch_call(0x426AEB, 0x424600, (void *)hk_addstone, "crystal pickup");
    g_terra = cfg("Game", "SyncTerrain", 1);   /* v0.17 */
    patch_call(0x41CC2F, NW_FX_CREATE, (void *)hk_ground_fx, "ground spell effect");
    patch_call(0x45E6BD, NW_FX_CREATE, (void *)hk_ground_fx, "emitter sub-effect");
    patch_call(0x45E74A, NW_FX_EMIT, (void *)hk_emit, "effect emitter");
    CloseHandle(CreateThread(NULL, 0, panel_reg, NULL, 0, NULL));   /* v0.11; v0.13 always (hub window) */
    if (cfg("Fixes", "AsyncClientInfo", 1)) fix_setclientinfo_async();
    if (cfg("Fixes", "SafeDisconnect", 1)) {
        static const BYTE old[5] = { 0x83, 0xEC, 0x08, 0x56, 0x57 };
        patch_jmp(0x4BDE40, old, (void *)nw_client_disconnect, "client disconnect");
    }
    if (cfg("Game", "Map", 1)) {           /* v0.9: the game blocks the map in a network game */
        static const BYTE j1[6] = { 0x0F, 0x85, 0x0A, 0x06, 0x00, 0x00 }, j2[6] = { 0x0F, 0x85, 0xBE, 0x00, 0x00, 0x00 };
        static const BYTE nop[6] = { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
        patch(0x4BC860, j1, nop, 6, "map key");
        patch(0x4EBA66, j2, nop, 6, "map toggle");
    }
}

BOOL WINAPI DllMain(HMODULE h, DWORD reason, void *res)
{
    if (reason == 1) { DisableThreadLibraryCalls(h); init(h); }
    return 1;
}
