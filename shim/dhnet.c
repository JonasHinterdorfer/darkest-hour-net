/* dhnet.dll - DirectPlay 4 replacement for Darkest Hour (this file: DLL glue + logging proxy).
 *
 * Darkest Hour creates DirectPlay through CoCreateInstance(CLSID_DirectPlay,
 * IID_IDirectPlay4A) and CoCreateInstance(CLSID_DirectPlayLobby,
 * IID_IDirectPlayLobby3A). An external "Darkest Hour.exe.manifest" maps those
 * CLSIDs to this DLL (registration-free COM). We load the system dplayx.dll,
 * wrap the objects it returns and log every call.
 *
 * Environment:
 *   DHNET_LOG   log file path (default: dhnet.log next to this DLL)
 *   DHNET_MODE  "net" (default: our own transport, see net.c),
 *               "proxy" (wrap the system dplayx and log) or "fail" (refuse objects)
 */
#define WIN32_LEAN_AND_MEAN
#define INITGUID
#include <windows.h>
#include <objbase.h>
#include <dplay.h>
#include <dplobby.h>
#include <stdio.h>
#include <stdarg.h>
#include "methods.h"
#include "dhnet.h"

static HMODULE g_self, g_real;
static CRITICAL_SECTION g_lock;
static FILE *g_log;
static int g_fail_mode, g_proxy_mode;
static LONG g_nomsg_count;

/* ---------- configuration ---------- */

static char g_ini[MAX_PATH];

/* Setting lookup: environment DHNET_<KEY> first, then [dhnet] <key> in dhnet.ini next to the DLL. */
int cfg_str(const char *key, const char *def, char *out, int n)
{
    char env[64] = "DHNET_";
    int i;
    for (i = 0; key[i] && i < 50; i++) env[6 + i] = (key[i] >= 'a' && key[i] <= 'z') ? key[i] - 32 : key[i];
    env[6 + i] = 0;
    if (GetEnvironmentVariableA(env, out, n)) return 1;
    GetPrivateProfileStringA("dhnet", key, def ? def : "", out, n, g_ini);
    return out[0] != 0;
}

DWORD cfg_dword(const char *key, DWORD def)
{
    char v[32];
    return cfg_str(key, NULL, v, sizeof v) ? strtoul(v, NULL, 0) : def;
}

/* ---------- logging ---------- */

void logf_(const char *fmt, ...)
{
    if (!g_log) return;
    va_list ap;
    EnterCriticalSection(&g_lock);
    fprintf(g_log, "%10lu t%04lx ", GetTickCount(), GetCurrentThreadId());
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
    LeaveCriticalSection(&g_lock);
}

void guid_str(const GUID *g, char *out)
{
    if (IsBadReadPtr(g, sizeof *g)) { strcpy(out, "{null}"); return; }
    sprintf(out, "{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
            g->Data1, g->Data2, g->Data3, g->Data4[0], g->Data4[1], g->Data4[2],
            g->Data4[3], g->Data4[4], g->Data4[5], g->Data4[6], g->Data4[7]);
}

void hexdump(const char *tag, const void *data, DWORD size)
{
    char line[3 * 64 + 1];
    const BYTE *b = data;
    DWORD n = size < 64 ? size : 64, i;
    if (!data || IsBadReadPtr(data, n)) { logf_("    %s <unreadable %lu bytes>", tag, size); return; }
    for (i = 0; i < n; i++) sprintf(line + 3 * i, "%02x ", b[i]);
    line[3 * n] = 0;
    logf_("    %s [%lu] %s%s", tag, size, line, size > n ? "..." : "");
}

const char *ansi_or_null(const char *s)
{
    return (s && !IsBadStringPtrA(s, 256)) ? s : "(null)";
}

void log_session(const char *tag, const DPSESSIONDESC2 *sd)
{
    char gi[40], ga[40];
    if (!sd || IsBadReadPtr(sd, sizeof *sd)) { logf_("    %s <none>", tag); return; }
    guid_str(&sd->guidInstance, gi);
    guid_str(&sd->guidApplication, ga);
    logf_("    %s flags=%08lx inst=%s app=%s max=%lu cur=%lu name=\"%s\" pw=\"%s\" user=%08lx %08lx %08lx %08lx",
          tag, sd->dwFlags, gi, ga, sd->dwMaxPlayers, sd->dwCurrentPlayers,
          ansi_or_null(sd->lpszSessionNameA), ansi_or_null(sd->lpszPasswordA),
          sd->dwUser1, sd->dwUser2, sd->dwUser3, sd->dwUser4);
}

/* ---------- interface proxy ---------- */

typedef struct Proxy {
    void **vtbl;     /* our vtable */
    IUnknown *real;  /* wrapped interface */
    const char *kind;
} Proxy;

#define REALFN(p, idx) ((*(void ***)(p)->real)[idx])

static void *g_dp_vtbl[DP_NSLOTS];
static void *g_lobby_vtbl[LOBBY_NSLOTS];

static Proxy *wrap(IUnknown *real, void **vtbl, const char *kind)
{
    Proxy *p = HeapAlloc(GetProcessHeap(), 0, sizeof *p);
    p->vtbl = vtbl; p->real = real; p->kind = kind;
    logf_("wrap %s real=%p proxy=%p", kind, (void *)real, (void *)p);
    return p;
}

static int is_dp_iid(REFIID r)
{
    return IsEqualGUID(r, &IID_IDirectPlay2) || IsEqualGUID(r, &IID_IDirectPlay2A) ||
           IsEqualGUID(r, &IID_IDirectPlay3) || IsEqualGUID(r, &IID_IDirectPlay3A) ||
           IsEqualGUID(r, &IID_IDirectPlay4) || IsEqualGUID(r, &IID_IDirectPlay4A);
}

static int is_lobby_iid(REFIID r)
{
    return IsEqualGUID(r, &IID_IDirectPlayLobby) || IsEqualGUID(r, &IID_IDirectPlayLobbyA) ||
           IsEqualGUID(r, &IID_IDirectPlayLobby2) || IsEqualGUID(r, &IID_IDirectPlayLobby2A) ||
           IsEqualGUID(r, &IID_IDirectPlayLobby3) || IsEqualGUID(r, &IID_IDirectPlayLobby3A);
}

/* Wrap an interface returned by the real implementation if we know its layout. */
static void *maybe_wrap(REFIID riid, void *obj)
{
    if (!obj) return obj;
    if (is_dp_iid(riid)) return wrap(obj, g_dp_vtbl, "IDirectPlay");
    if (is_lobby_iid(riid)) return wrap(obj, g_lobby_vtbl, "IDirectPlayLobby");
    return obj;
}

static HRESULT WINAPI px_QueryInterface(Proxy *p, REFIID riid, void **out)
{
    char g[40];
    HRESULT hr = ((HRESULT (WINAPI *)(IUnknown *, REFIID, void **))REALFN(p, 0))(p->real, riid, out);
    guid_str(riid, g);
    logf_("%s[%p]::QueryInterface(%s) = %08lx", p->kind, (void *)p, g, hr);
    if (SUCCEEDED(hr) && out) *out = maybe_wrap(riid, *out);
    return hr;
}

static ULONG WINAPI px_AddRef(Proxy *p)
{
    ULONG r = ((ULONG (WINAPI *)(IUnknown *))REALFN(p, 1))(p->real);
    logf_("%s[%p]::AddRef = %lu", p->kind, (void *)p, r);
    return r;
}

static ULONG WINAPI px_Release(Proxy *p)
{
    ULONG r = ((ULONG (WINAPI *)(IUnknown *))REALFN(p, 2))(p->real);
    logf_("%s[%p]::Release = %lu", p->kind, (void *)p, r);
    if (r == 0) HeapFree(GetProcessHeap(), 0, p);
    return r;
}

/* ---------- per-method decoding ---------- */

/* Collapse identical consecutive calls (the game polls EnumSessions/EnumPlayers
 * many times per second). Returns 1 if this call repeats the previous one. */
static int is_repeat(Proxy *p, int idx, const DWORD *a, int n)
{
    static Proxy *last_p; static int last_idx = -1, last_n; static DWORD last_a[9];
    static LONG repeats;
    int same;
    EnterCriticalSection(&g_lock);
    same = p == last_p && idx == last_idx && n == last_n && !memcmp(a, last_a, n * sizeof *a);
    if (same) repeats++;
    else {
        if (repeats) logf_("    (previous call repeated %ld more times)", repeats);
        repeats = 0; last_p = p; last_idx = idx; last_n = n; memcpy(last_a, a, n * sizeof *a);
    }
    LeaveCriticalSection(&g_lock);
    return same;
}

static int dp_pre(Proxy *p, int idx, const char *name, DWORD *a, int n)
{
    if (idx == 25) return 0; /* Receive: log after the call */
    if (is_repeat(p, idx, a, n)) return 0;
    char args[160] = ""; int i, o = 0;
    for (i = 0; i < n; i++) o += sprintf(args + o, i ? ", %08lx" : "%08lx", a[i]);
    logf_("%s[%p]::%s(%s)", p->kind, (void *)p, name, args);
    switch (idx) {
    case 13: log_session("filter", (DPSESSIONDESC2 *)a[0]); break;                /* EnumSessions */
    case 24: log_session("desc", (DPSESSIONDESC2 *)a[0]); break;                  /* Open */
    case 31: log_session("desc", (DPSESSIONDESC2 *)a[0]); break;                  /* SetSessionDesc */
    case 26: hexdump("data", (void *)a[3], a[4]); break;                          /* Send */
    case 49: hexdump("data", (void *)a[3], a[4]); break;                          /* SendEx */
    case 38: hexdump("connection", (void *)a[0], 128); break;                     /* InitializeConnection */
    case 6: { DPNAME *nm = (DPNAME *)a[1];                                        /* CreatePlayer */
        if (nm && !IsBadReadPtr(nm, sizeof *nm))
            logf_("    name short=\"%s\" long=\"%s\"", ansi_or_null(nm->lpszShortNameA), ansi_or_null(nm->lpszLongNameA));
        break; }
    }
    return 1;
}

static void dp_post(Proxy *p, int idx, const char *name, DWORD *a, int n, DWORD hr, int logged)
{
    (void)n;
    if (idx == 25) { /* Receive(lpidFrom, lpidTo, flags, data, lpSize) */
        if (hr == (DWORD)DPERR_NOMESSAGES) { InterlockedIncrement(&g_nomsg_count); return; }
        LONG skipped = InterlockedExchange(&g_nomsg_count, 0);
        DPID *from = (DPID *)a[0], *to = (DPID *)a[1];
        DWORD *sz = (DWORD *)a[4];
        logf_("%s[%p]::Receive(flags=%08lx) = %08lx from=%08lx to=%08lx size=%lu (after %ld empty polls)",
              p->kind, (void *)p, a[2], hr, from ? *from : 0, to ? *to : 0, sz ? *sz : 0, skipped);
        if (hr == DP_OK && sz) hexdump("data", (void *)a[3], *sz);
        return;
    }
    if (logged) logf_("    -> %s = %08lx", name, hr);
    if (idx == 6 && hr == DP_OK && a[0]) logf_("    new player id %08lx", *(DPID *)a[0]);
    if (idx == 22 && hr == DP_OK) log_session("current", (DPSESSIONDESC2 *)a[0]);
}

static int lobby_pre(Proxy *p, int idx, const char *name, DWORD *a, int n)
{
    char args[160] = ""; int i, o = 0;
    for (i = 0; i < n; i++) o += sprintf(args + o, i ? ", %08lx" : "%08lx", a[i]);
    logf_("%s[%p]::%s(%s)", p->kind, (void *)p, name, args);
    if (idx == 14) { /* CreateCompoundAddress(elements, count, ...) */
        DPCOMPOUNDADDRESSELEMENT *e = (DPCOMPOUNDADDRESSELEMENT *)a[0];
        for (i = 0; e && i < (int)a[1] && !IsBadReadPtr(&e[i], sizeof e[i]); i++) {
            char g[40]; guid_str(&e[i].guidDataType, g);
            logf_("    element %d type=%s size=%lu", i, g, e[i].dwDataSize);
            if (IsEqualGUID(&e[i].guidDataType, &DPAID_INet)) logf_("      inet=\"%s\"", ansi_or_null(e[i].lpData));
            else if (e[i].dwDataSize == sizeof(GUID)) { guid_str(e[i].lpData, g); logf_("      guid=%s", g); }
            else hexdump("data", e[i].lpData, e[i].dwDataSize);
        }
    }
    return 1;
}

static void lobby_post(Proxy *p, int idx, const char *name, DWORD *a, int n, DWORD hr, int logged)
{
    (void)p; (void)n;
    if (logged) logf_("    -> %s = %08lx", name, hr);
    if (idx == 14 && hr == DP_OK && a[3]) hexdump("address", (void *)a[2], *(DWORD *)a[3]);
}

/* ---------- generated wrappers ---------- */

#define DEFINE_WRAPPER(prefix, idx, name, n)                                         \
    static DWORD WINAPI prefix##_##name(Proxy *p P##n)                               \
    {                                                                                \
        DWORD a[] = { L##n };                                                        \
        int logged = prefix##_pre(p, idx, #name, a, n);                              \
        DWORD hr = ((DWORD (WINAPI *)(IUnknown * T##n))REALFN(p, idx))(p->real A##n); \
        prefix##_post(p, idx, #name, a, n, hr, logged);                              \
        return hr;                                                                   \
    }
#define DP_WRAP(idx, name, n) DEFINE_WRAPPER(dp, idx, name, n)
#define LOBBY_WRAP(idx, name, n) DEFINE_WRAPPER(lobby, idx, name, n)
DP_METHODS(DP_WRAP)
LOBBY_METHODS(LOBBY_WRAP)

/* Lobby Connect/ConnectEx hand out an IDirectPlay object: wrap it too. */
static DWORD WINAPI lobby_Connect_wrapped(Proxy *p, DWORD flags, DWORD out, DWORD outer)
{
    DWORD hr = lobby_Connect(p, flags, out, outer);
    if (hr == DP_OK && out) *(void **)out = maybe_wrap(&IID_IDirectPlay2, *(void **)out);
    return hr;
}
static DWORD WINAPI lobby_ConnectEx_wrapped(Proxy *p, DWORD flags, DWORD riid, DWORD out, DWORD outer)
{
    DWORD hr = lobby_ConnectEx(p, flags, riid, out, outer);
    if (hr == DP_OK && out) *(void **)out = maybe_wrap((REFIID)riid, *(void **)out);
    return hr;
}

static void init_vtables(void)
{
    g_dp_vtbl[0] = g_lobby_vtbl[0] = (void *)px_QueryInterface;
    g_dp_vtbl[1] = g_lobby_vtbl[1] = (void *)px_AddRef;
    g_dp_vtbl[2] = g_lobby_vtbl[2] = (void *)px_Release;
#define DP_SLOT(idx, name, n) g_dp_vtbl[idx] = (void *)dp_##name;
#define LOBBY_SLOT(idx, name, n) g_lobby_vtbl[idx] = (void *)lobby_##name;
    DP_METHODS(DP_SLOT)
    LOBBY_METHODS(LOBBY_SLOT)
    g_lobby_vtbl[3] = (void *)lobby_Connect_wrapped;
    g_lobby_vtbl[15] = (void *)lobby_ConnectEx_wrapped;
}

/* ---------- class factory ---------- */

typedef struct Factory {
    const IClassFactoryVtbl *vtbl;
    IClassFactory *real;
    CLSID clsid;
    LONG ref;
} Factory;

static HRESULT WINAPI cf_QueryInterface(IClassFactory *This, REFIID riid, void **out)
{
    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IClassFactory)) {
        *out = This; This->lpVtbl->AddRef(This); return S_OK;
    }
    *out = NULL; return E_NOINTERFACE;
}
static ULONG WINAPI cf_AddRef(IClassFactory *This) { return InterlockedIncrement(&((Factory *)This)->ref); }
static ULONG WINAPI cf_Release(IClassFactory *This)
{
    Factory *f = (Factory *)This;
    ULONG r = InterlockedDecrement(&f->ref);
    if (!r) { f->real->lpVtbl->Release(f->real); HeapFree(GetProcessHeap(), 0, f); }
    return r;
}
static HRESULT WINAPI cf_CreateInstance(IClassFactory *This, IUnknown *outer, REFIID riid, void **out)
{
    Factory *f = (Factory *)This;
    char g[40];
    HRESULT hr = f->real->lpVtbl->CreateInstance(f->real, outer, riid, out);
    guid_str(riid, g);
    logf_("CreateInstance(riid=%s) = %08lx", g, hr);
    if (SUCCEEDED(hr) && !outer) *out = maybe_wrap(riid, *out);
    return hr;
}
static HRESULT WINAPI cf_LockServer(IClassFactory *This, BOOL lock)
{
    Factory *f = (Factory *)This;
    return f->real->lpVtbl->LockServer(f->real, lock);
}
static const IClassFactoryVtbl cf_vtbl = {
    cf_QueryInterface, cf_AddRef, cf_Release, cf_CreateInstance, cf_LockServer
};

/* ---------- exports ---------- */

static HRESULT load_real(void)
{
    char path[MAX_PATH];
    if (g_real) return S_OK;
    GetSystemDirectoryA(path, sizeof path);
    strcat(path, "\\dplayx.dll");
    g_real = LoadLibraryA(path);
    logf_("load real %s -> %p (err %lu)", path, (void *)g_real, g_real ? 0 : GetLastError());
    return g_real ? S_OK : E_FAIL;
}

HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void **out)
{
    char c[40], i[40];
    guid_str(rclsid, c); guid_str(riid, i);
    logf_("DllGetClassObject(clsid=%s riid=%s)%s", c, i, g_fail_mode ? " [fail mode]" : "");
    *out = NULL;
    if (g_fail_mode) return CLASS_E_CLASSNOTAVAILABLE;
    if (!g_proxy_mode) return net_get_class_object(rclsid, riid, out);
    if (FAILED(load_real())) return CLASS_E_CLASSNOTAVAILABLE;

    HRESULT (WINAPI *real_gco)(REFCLSID, REFIID, void **) =
        (void *)GetProcAddress(g_real, "DllGetClassObject");
    IClassFactory *rf = NULL;
    HRESULT hr = real_gco ? real_gco(rclsid, &IID_IClassFactory, (void **)&rf) : E_FAIL;
    logf_("  real DllGetClassObject = %08lx", hr);
    if (FAILED(hr)) return hr;

    Factory *f = HeapAlloc(GetProcessHeap(), 0, sizeof *f);
    f->vtbl = &cf_vtbl; f->real = rf; f->clsid = *rclsid; f->ref = 1;
    hr = cf_QueryInterface((IClassFactory *)f, riid, out);
    cf_Release((IClassFactory *)f);
    return hr;
}

HRESULT WINAPI DllCanUnloadNow(void) { return S_FALSE; }

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        char path[MAX_PATH], mode[32], *slash;
        g_self = inst;
        DisableThreadLibraryCalls(inst);
        InitializeCriticalSection(&g_lock);
        GetModuleFileNameA(inst, g_ini, sizeof g_ini);
        slash = strrchr(g_ini, '\\');
        strcpy(slash ? slash + 1 : g_ini, "dhnet.ini");
        if (!cfg_str("log", NULL, path, sizeof path)) {
            strcpy(path, g_ini);
            strcpy(path + strlen(path) - 3, "log");
        }
        if (lstrcmpiA(path, "off")) g_log = fopen(path, "a");
        if (cfg_str("mode", NULL, mode, sizeof mode)) {
            if (!lstrcmpiA(mode, "fail")) g_fail_mode = 1;
            else if (!lstrcmpiA(mode, "proxy")) g_proxy_mode = 1;
        }
        init_vtables();
        logf_("dhnet attach (version " DHNET_VERSION ") mode=%s",
              g_fail_mode ? "fail" : g_proxy_mode ? "proxy" : "net");
    } else if (reason == DLL_PROCESS_DETACH) {
        logf_("dhnet detach");
        net_shutdown();
        if (g_log) fclose(g_log);
    }
    return TRUE;
}
