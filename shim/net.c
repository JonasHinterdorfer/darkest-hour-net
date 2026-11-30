/* net.c - our own IDirectPlay4A / IDirectPlayLobby3A for Darkest Hour.
 *
 * Only the subset the game calls is implemented (see docs/findings.md);
 * every other method logs "UNIMPLEMENTED" and returns DPERR_UNSUPPORTED.
 *
 * Model: client/server star. The host listens on TCP+UDP port DHNET_PORT
 * (default 2300). Clients find it by a query: to the IP typed in the game's
 * Internet screen over TCP (F_ENUMQ, works through NAT/VPN/firewalls) and UDP,
 * else by UDP broadcast + DHNET_HOSTS. Then they make ONE outbound TCP connection. The host relays every message, so nobody ever
 * needs inbound connectivity except the host on one port.
 *
 * TCP frame: u32 length (of type+body), u8 type, body. All little-endian.
 */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <objbase.h>
#include <dplay.h>
#include <dplobby.h>
#include <stdio.h>
#include <stddef.h>
#include "methods.h"
#include "dhnet.h"

#define MAXPLAYERS 64
#define MAXCONNS   32
#define MAXFOUND   16
#define NAMELEN    64
#define ENUM_MAGIC 0x314e4844 /* "DHN1" */

enum { F_JOIN = 1, F_WELCOME, F_REFUSE, F_PLAYER_ADD, F_PLAYER_DEL, F_DATA, F_SESSDESC,
       F_ENUMQ, F_ENUMR }; /* ENUMQ: app GUID; ENUMR: u16 port + SessWire (one-shot TCP query) */
enum { U_ENUM_REQ = 1, U_ENUM_REPLY };
enum { ROLE_NONE, ROLE_HOST, ROLE_CLIENT };

#pragma pack(push, 1)
typedef struct SessWire {
    DWORD flags; GUID inst, app;
    DWORD max, cur, user[4];
    char name[NAMELEN];
} SessWire;
typedef struct EnumPkt { DWORD magic; DWORD type; GUID app; WORD port; SessWire sess; } EnumPkt;
typedef struct PlayerWire { DPID id; DWORD flags; char name[NAMELEN]; } PlayerWire;
typedef struct DataHdr { DPID from, to; DWORD flags; } DataHdr;
#pragma pack(pop)

typedef struct Msg {
    struct Msg *next;
    DPID from, to;
    DWORD size;
    int nfix; DWORD fix[4];  /* offsets of pointer fields holding buffer-relative offsets */
    BYTE data[];
} Msg;

typedef struct Conn {
    SOCKET s;
    BYTE *buf; DWORD len, cap;
} Conn;

typedef struct Player {
    DPID id; int local;
    Conn *owner;              /* host: connection the player lives behind */
    char name[NAMELEN];
} Player;

typedef struct Found {
    SessWire sess; struct sockaddr_in addr; DWORD seen;
} Found;

typedef struct DP {
    void **vtbl; LONG ref;
    CRITICAL_SECTION cs;
    int initialized, role;
    char inet[128];
    WORD port;
    SessWire sess;
    Player players[MAXPLAYERS]; int nplayers;
    DPID local_id; HANDLE local_event;
    Msg *qhead, *qtail;
    SOCKET udp, lsock;
    Conn conns[MAXCONNS]; int nconns;  /* host: clients; client: conns[0] = host */
    Found found[MAXFOUND]; int nfound; DWORD last_query;
    HANDLE thread, welcome_evt; volatile LONG stop; HRESULT join_result;
    volatile LONG probing;  /* a TCP enum query is in flight */
    BYTE selmsg[256]; DWORD selsize;  /* host: the game's last "scenario chosen" lobby message */
    LONG sent, recvd;
} DP;

typedef struct Lobby { void **vtbl; LONG ref; } Lobby;

static void *g_net_dp_vtbl[DP_NSLOTS];
static void *g_net_lobby_vtbl[LOBBY_NSLOTS];
static int g_wsa_started, g_trace;
static DP *g_active; /* for shutdown */

/* ---------- small helpers ---------- */


static void copy_name(char *dst, const char *src)
{
    lstrcpynA(dst, (src && !IsBadStringPtrA(src, NAMELEN)) ? src : "", NAMELEN);
}

static DPID new_dpid(void)
{
    static LONG counter;
    DWORD r = GetTickCount() * 2654435761u ^ (GetCurrentProcessId() << 12) ^ (DWORD)InterlockedIncrement(&counter) * 40503u;
    return (r & 0x0fffffff) | 0x10000000; /* never 0 (all/system) or 1 (server player) */
}

static Player *find_player(DP *dp, DPID id)
{
    for (int i = 0; i < dp->nplayers; i++) if (dp->players[i].id == id) return &dp->players[i];
    return NULL;
}

static void remove_player(DP *dp, DPID id)
{
    for (int i = 0; i < dp->nplayers; i++)
        if (dp->players[i].id == id) { dp->players[i] = dp->players[--dp->nplayers]; return; }
}

/* ---------- message queue ---------- */

static Msg *msg_new(DPID from, DPID to, const void *data, DWORD size)
{
    Msg *m = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *m + size);
    m->from = from; m->to = to; m->size = size;
    if (data) memcpy(m->data, data, size);
    return m;
}

static void enqueue(DP *dp, Msg *m)
{
    if (dp->qtail) dp->qtail->next = m; else dp->qhead = m;
    dp->qtail = m;
    InterlockedIncrement(&dp->recvd);
    if (dp->local_event) SetEvent(dp->local_event);
}

static void queue_clear(DP *dp)
{
    while (dp->qhead) { Msg *n = dp->qhead->next; HeapFree(GetProcessHeap(), 0, dp->qhead); dp->qhead = n; }
    dp->qtail = NULL;
}

/* System messages: struct followed by the short name; pointer fields hold offsets until Receive. */
static void sys_create_player(DP *dp, const Player *pl)
{
    DWORD nl = strlen(pl->name) + 1, size = sizeof(DPMSG_CREATEPLAYERORGROUP) + nl;
    Msg *m = msg_new(DPID_SYSMSG, dp->local_id, NULL, size);
    DPMSG_CREATEPLAYERORGROUP *c = (void *)m->data;
    c->dwType = DPSYS_CREATEPLAYERORGROUP;
    c->dwPlayerType = DPPLAYERTYPE_PLAYER;
    c->dpId = pl->id;
    c->dwCurrentPlayers = dp->nplayers;
    c->dpnName.dwSize = sizeof(DPNAME);
    c->dpnName.lpszShortNameA = (LPSTR)sizeof(DPMSG_CREATEPLAYERORGROUP);
    memcpy(m->data + sizeof *c, pl->name, nl);
    m->fix[m->nfix++] = offsetof(DPMSG_CREATEPLAYERORGROUP, dpnName.lpszShortNameA);
    enqueue(dp, m);
}

static void sys_destroy_player(DP *dp, const Player *pl)
{
    DWORD nl = strlen(pl->name) + 1, size = sizeof(DPMSG_DESTROYPLAYERORGROUP) + nl;
    Msg *m = msg_new(DPID_SYSMSG, dp->local_id, NULL, size);
    DPMSG_DESTROYPLAYERORGROUP *d = (void *)m->data;
    d->dwType = DPSYS_DESTROYPLAYERORGROUP;
    d->dwPlayerType = DPPLAYERTYPE_PLAYER;
    d->dpId = pl->id;
    d->dpnName.dwSize = sizeof(DPNAME);
    d->dpnName.lpszShortNameA = (LPSTR)sizeof(DPMSG_DESTROYPLAYERORGROUP);
    memcpy(m->data + sizeof *d, pl->name, nl);
    m->fix[m->nfix++] = offsetof(DPMSG_DESTROYPLAYERORGROUP, dpnName.lpszShortNameA);
    enqueue(dp, m);
}

static void fill_desc(const SessWire *w, DPSESSIONDESC2 *d)
{
    memset(d, 0, sizeof *d);
    d->dwSize = sizeof *d;
    d->dwFlags = w->flags;
    d->guidInstance = w->inst;
    d->guidApplication = w->app;
    d->dwMaxPlayers = w->max;
    d->dwCurrentPlayers = w->cur;
    d->dwUser1 = w->user[0]; d->dwUser2 = w->user[1]; d->dwUser3 = w->user[2]; d->dwUser4 = w->user[3];
}

static void sys_set_session_desc(DP *dp)
{
    DWORD nl = strlen(dp->sess.name) + 1, size = sizeof(DPMSG_SETSESSIONDESC) + nl;
    Msg *m = msg_new(DPID_SYSMSG, dp->local_id, NULL, size);
    DPMSG_SETSESSIONDESC *s = (void *)m->data;
    s->dwType = DPSYS_SETSESSIONDESC;
    fill_desc(&dp->sess, &s->dpDesc);
    s->dpDesc.lpszSessionNameA = (LPSTR)sizeof(DPMSG_SETSESSIONDESC);
    memcpy(m->data + sizeof *s, dp->sess.name, nl);
    m->fix[m->nfix++] = offsetof(DPMSG_SETSESSIONDESC, dpDesc.lpszSessionNameA);
    enqueue(dp, m);
}

static void sys_session_lost(DP *dp)
{
    DWORD t = DPSYS_SESSIONLOST;
    enqueue(dp, msg_new(DPID_SYSMSG, dp->local_id, &t, sizeof t));
}

/* ---------- sockets ---------- */

static int net_start(void)
{
    WSADATA w;
    if (!g_wsa_started && WSAStartup(MAKEWORD(2, 2), &w) == 0) g_wsa_started = 1;
    return g_wsa_started;
}

static void set_nonblocking(SOCKET s)
{
    u_long one = 1;
    ioctlsocket(s, FIONBIO, &one);
}

/* Sockets are non-blocking (the network thread must never block while holding
 * the lock); senders wait up to 10 s for buffer space before giving up. */
static int send_all(SOCKET s, const void *buf, int len)
{
    const char *p = buf;
    while (len > 0) {
        int n = send(s, p, len, 0);
        if (n > 0) { p += n; len -= n; continue; }
        if (n < 0 && WSAGetLastError() == WSAEWOULDBLOCK) {
            fd_set wr; struct timeval tv = { 10, 0 };
            FD_ZERO(&wr); FD_SET(s, &wr);
            if (select(0, NULL, &wr, NULL, &tv) == 1) continue;
        }
        return 0;
    }
    return 1;
}

static void conn_send(DP *dp, Conn *c, BYTE type, const void *a, DWORD alen, const void *b, DWORD blen)
{
    BYTE hdr[5];
    DWORD len = 1 + alen + blen;
    if (c->s == INVALID_SOCKET) return;
    memcpy(hdr, &len, 4); hdr[4] = type;
    /* one send per frame part; TCP_NODELAY is on, small frames are fine */
    if (!send_all(c->s, hdr, 5) || (alen && !send_all(c->s, a, alen)) || (blen && !send_all(c->s, b, blen))) {
        logf_("net: send failed on socket %u (err %d)", (unsigned)c->s, WSAGetLastError());
        shutdown(c->s, SD_BOTH); /* the network thread notices and cleans up */
    }
    (void)dp;
}

static void conn_init(Conn *c, SOCKET s)
{
    BOOL one = TRUE;
    memset(c, 0, sizeof *c);
    c->s = s;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (char *)&one, sizeof one);
    set_nonblocking(s);
}

static void conn_close(Conn *c)
{
    if (c->s != INVALID_SOCKET) closesocket(c->s);
    c->s = INVALID_SOCKET;
    HeapFree(GetProcessHeap(), 0, c->buf);
    c->buf = NULL; c->len = c->cap = 0;
}

static int resolve(const char *host, struct sockaddr_in *out, WORD defport)
{
    char h[128], *colon;
    lstrcpynA(h, host, sizeof h);
    memset(out, 0, sizeof *out);
    out->sin_family = AF_INET;
    out->sin_port = htons(defport);
    if ((colon = strrchr(h, ':'))) { *colon = 0; out->sin_port = htons((WORD)atoi(colon + 1)); }
    out->sin_addr.s_addr = inet_addr(h);
    if (out->sin_addr.s_addr == INADDR_NONE) {
        struct hostent *he = gethostbyname(h);
        if (!he) return 0;
        memcpy(&out->sin_addr, he->h_addr_list[0], 4);
    }
    return 1;
}

static void wire_players(DP *dp, PlayerWire *out, int *n)
{
    *n = dp->nplayers;
    for (int i = 0; i < dp->nplayers; i++) {
        out[i].id = dp->players[i].id; out[i].flags = 0;
        memcpy(out[i].name, dp->players[i].name, NAMELEN);
    }
}

/* Host: deliver one game message, never back to where it came from. */
static void host_route(DP *dp, DPID from, DPID to, DWORD flags, const BYTE *data, DWORD size, Conn *origin)
{
    DataHdr h = { from, to, flags };
    if (to == DPID_ALLPLAYERS) {
        if (dp->local_id && from != dp->local_id) enqueue(dp, msg_new(from, dp->local_id, data, size));
        for (int i = 0; i < dp->nconns; i++)
            if (&dp->conns[i] != origin) conn_send(dp, &dp->conns[i], F_DATA, &h, sizeof h, data, size);
    } else if (to == dp->local_id) {
        enqueue(dp, msg_new(from, to, data, size));
    } else {
        Player *pl = find_player(dp, to);
        if (pl && pl->owner && pl->owner != origin) conn_send(dp, pl->owner, F_DATA, &h, sizeof h, data, size);
        else if (!pl) logf_("net: message to unknown player %08lx dropped", to);
    }
}

static void host_drop_conn(DP *dp, int idx)
{
    Conn *c = &dp->conns[idx];
    logf_("net: client connection %d closed", idx);
    for (int i = dp->nplayers - 1; i >= 0; i--) {
        if (dp->players[i].owner != c) continue;
        Player pl = dp->players[i];
        remove_player(dp, pl.id);
        dp->sess.cur = dp->nplayers;
        sys_destroy_player(dp, &pl);
        for (int k = 0; k < dp->nconns; k++)
            if (k != idx) conn_send(dp, &dp->conns[k], F_PLAYER_DEL, &pl.id, sizeof pl.id, NULL, 0);
    }
    conn_close(c);
    /* keep owner pointers valid: move the last connection into this slot */
    int last = dp->nconns - 1;
    if (idx != last) {
        dp->conns[idx] = dp->conns[last];
        for (int i = 0; i < dp->nplayers; i++) if (dp->players[i].owner == &dp->conns[last]) dp->players[i].owner = &dp->conns[idx];
    }
    dp->nconns--;
}

/* ---------- lobby catch-up ----------
 * In the lobby the host's game announces the chosen scenario or save once (message type
 * 0x0002, 156 bytes, path at offset 20, e.g. "scenarios\\save games\\autosave"). For a save
 * it then sends the file to the players present. A player who joins later never hears of
 * it, so the host had to pick again. The host shim keeps the last announcement and gives it
 * to each player who joins afterwards. */
static void host_note_selection(DP *dp, const BYTE *m, DWORD size)
{
    if (size < 30 || size > sizeof dp->selmsg || *(const WORD *)(m + 2) != 0x0002) return;
    if (strncmp((const char *)m + 20, "scenarios\\", 10)) return;
    EnterCriticalSection(&dp->cs);
    memcpy(dp->selmsg, m, size); dp->selsize = size;
    LeaveCriticalSection(&dp->cs);
    logf_("lobby: host chose \"%.100s\"", (const char *)m + 20);
}

static void host_catch_up(DP *dp, Conn *c)
{
    if (!dp->selsize || !dp->local_id || (dp->sess.flags & (DPSESSION_JOINDISABLED | DPSESSION_NEWPLAYERSDISABLED))) return;
    DataHdr h = { dp->local_id, DPID_ALLPLAYERS, DPSEND_GUARANTEED };
    conn_send(dp, c, F_DATA, &h, sizeof h, dp->selmsg, dp->selsize);
    logf_("lobby: told the new player about \"%.100s\"", (const char *)dp->selmsg + 20);
}

/* Handle one complete frame. Returns 0 if the connection should be dropped. */
static int handle_frame(DP *dp, Conn *c, BYTE type, const BYTE *b, DWORD n)
{
    if (dp->role == ROLE_HOST) {
        switch (type) {
        case F_JOIN: {
            PlayerWire pw[MAXPLAYERS]; int np;
            if (n < sizeof(GUID) || !IsEqualGUID((const GUID *)b, &dp->sess.inst)) {
                HRESULT hr = DPERR_NOSESSIONS; conn_send(dp, c, F_REFUSE, &hr, sizeof hr, NULL, 0); return 1;
            }
            if (dp->sess.flags & (DPSESSION_JOINDISABLED | DPSESSION_NEWPLAYERSDISABLED) || dp->nplayers >= (int)dp->sess.max) {
                HRESULT hr = DPERR_NONEWPLAYERS;
                logf_("net: join refused (session flags %08lx, %d players)", dp->sess.flags, dp->nplayers);
                conn_send(dp, c, F_REFUSE, &hr, sizeof hr, NULL, 0); return 1;
            }
            wire_players(dp, pw, &np);
            conn_send(dp, c, F_WELCOME, &dp->sess, sizeof dp->sess, pw, np * sizeof *pw);
            logf_("net: client joined (%d players so far)", np);
            return 1; }
        case F_PLAYER_ADD: {
            const PlayerWire *w = (const void *)b;
            if (n < sizeof *w || dp->nplayers >= MAXPLAYERS) return 0;
            Player *pl = &dp->players[dp->nplayers++];
            memset(pl, 0, sizeof *pl);
            pl->id = w->id; pl->owner = c; memcpy(pl->name, w->name, NAMELEN); pl->name[NAMELEN - 1] = 0;
            dp->sess.cur = dp->nplayers;
            logf_("net: player %08lx \"%s\" added", pl->id, pl->name);
            if (dp->local_id) sys_create_player(dp, pl);
            for (int i = 0; i < dp->nconns; i++) if (&dp->conns[i] != c) conn_send(dp, &dp->conns[i], F_PLAYER_ADD, w, sizeof *w, NULL, 0);
            host_catch_up(dp, c);
            return 1; }
        case F_PLAYER_DEL: {
            if (n < sizeof(DPID)) return 0;
            DPID id = *(const DPID *)b; Player *pl = find_player(dp, id);
            if (!pl || pl->owner != c) return 1;
            Player copy = *pl; remove_player(dp, id); dp->sess.cur = dp->nplayers;
            sys_destroy_player(dp, &copy);
            for (int i = 0; i < dp->nconns; i++) if (&dp->conns[i] != c) conn_send(dp, &dp->conns[i], F_PLAYER_DEL, &id, sizeof id, NULL, 0);
            return 1; }
        case F_DATA: {
            if (n < sizeof(DataHdr)) return 0;
            const DataHdr *h = (const void *)b;
            host_route(dp, h->from, h->to, h->flags, b + sizeof *h, n - sizeof *h, c);
            return 1; }
        case F_ENUMQ:
            if (n >= sizeof(GUID) && IsEqualGUID((const GUID *)b, &dp->sess.app))
                conn_send(dp, c, F_ENUMR, &dp->port, sizeof dp->port, &dp->sess, sizeof dp->sess);
            return 1;
        }
    } else if (dp->role == ROLE_CLIENT) {
        switch (type) {
        case F_WELCOME: {
            if (n < sizeof(SessWire)) return 0;
            const PlayerWire *pw = (const void *)(b + sizeof(SessWire));
            int np = (n - sizeof(SessWire)) / sizeof *pw;
            memcpy(&dp->sess, b, sizeof dp->sess);
            dp->nplayers = 0;
            for (int i = 0; i < np && i < MAXPLAYERS; i++) {
                Player *pl = &dp->players[dp->nplayers++];
                memset(pl, 0, sizeof *pl);
                pl->id = pw[i].id; memcpy(pl->name, pw[i].name, NAMELEN); pl->name[NAMELEN - 1] = 0;
            }
            dp->join_result = DP_OK; SetEvent(dp->welcome_evt);
            return 1; }
        case F_REFUSE:
            dp->join_result = n >= 4 ? *(const HRESULT *)b : DPERR_NOSESSIONS;
            SetEvent(dp->welcome_evt);
            return 1;
        case F_PLAYER_ADD: {
            const PlayerWire *w = (const void *)b;
            if (n < sizeof *w || dp->nplayers >= MAXPLAYERS || find_player(dp, w->id)) return 1;
            Player *pl = &dp->players[dp->nplayers++];
            memset(pl, 0, sizeof *pl);
            pl->id = w->id; memcpy(pl->name, w->name, NAMELEN); pl->name[NAMELEN - 1] = 0;
            if (dp->local_id) sys_create_player(dp, pl);
            return 1; }
        case F_PLAYER_DEL: {
            if (n < sizeof(DPID)) return 0;
            Player *pl = find_player(dp, *(const DPID *)b);
            if (pl) { Player copy = *pl; remove_player(dp, copy.id); sys_destroy_player(dp, &copy); }
            return 1; }
        case F_DATA: {
            if (n < sizeof(DataHdr)) return 0;
            const DataHdr *h = (const void *)b;
            enqueue(dp, msg_new(h->from, h->to == DPID_ALLPLAYERS ? dp->local_id : h->to, b + sizeof *h, n - sizeof *h));
            return 1; }
        case F_SESSDESC:
            if (n < sizeof(SessWire)) return 0;
            memcpy(&dp->sess, b, sizeof dp->sess);
            sys_set_session_desc(dp);
            return 1;
        }
    }
    logf_("net: unexpected frame type %u (%lu bytes) in role %d", type, n, dp->role);
    return 1;
}

/* Read what is available; returns 0 when the connection is gone. */
static int conn_read(DP *dp, Conn *c)
{
    if (c->cap - c->len < 65536) {
        c->cap = c->cap ? c->cap * 2 : 131072;
        c->buf = c->buf ? HeapReAlloc(GetProcessHeap(), 0, c->buf, c->cap) : HeapAlloc(GetProcessHeap(), 0, c->cap);
    }
    int r = recv(c->s, (char *)c->buf + c->len, c->cap - c->len, 0);
    if (r < 0 && WSAGetLastError() == WSAEWOULDBLOCK) return 1;
    if (r <= 0) return 0;
    c->len += r;
    DWORD off = 0;
    while (c->len - off >= 5) {
        DWORD flen; memcpy(&flen, c->buf + off, 4);
        if (flen == 0 || flen > 16 * 1024 * 1024) { logf_("net: bad frame length %lu", flen); return 0; }
        if (c->len - off - 4 < flen) break;
        if (!handle_frame(dp, c, c->buf[off + 4], c->buf + off + 5, flen - 1)) return 0;
        off += 4 + flen;
    }
    memmove(c->buf, c->buf + off, c->len - off);
    c->len -= off;
    return 1;
}

/* Remember (or refresh) a session we heard about. Caller holds dp->cs. */
static void add_found(DP *dp, const SessWire *sess, struct sockaddr_in addr, const char *how)
{
    int i;
    for (i = 0; i < dp->nfound; i++) if (IsEqualGUID(&dp->found[i].sess.inst, &sess->inst)) break;
    if (i == dp->nfound) {
        if (dp->nfound == MAXFOUND) return;
        dp->nfound++;
        logf_("net: found session \"%.63s\" at %s:%u (%s)", sess->name, inet_ntoa(addr.sin_addr), ntohs(addr.sin_port), how);
    }
    dp->found[i].sess = *sess; dp->found[i].sess.name[NAMELEN - 1] = 0;
    dp->found[i].addr = addr; dp->found[i].seen = GetTickCount();
}

static void handle_udp(DP *dp)
{
    EnumPkt pkt; struct sockaddr_in from; int fl = sizeof from;
    int r = recvfrom(dp->udp, (char *)&pkt, sizeof pkt, 0, (struct sockaddr *)&from, &fl);
    if (r < (int)offsetof(EnumPkt, sess) || pkt.magic != ENUM_MAGIC) return;
    if (pkt.type == U_ENUM_REQ && dp->role == ROLE_HOST && IsEqualGUID(&pkt.app, &dp->sess.app)) {
        EnumPkt rep = { ENUM_MAGIC, U_ENUM_REPLY, dp->sess.app, dp->port, dp->sess };
        sendto(dp->udp, (char *)&rep, sizeof rep, 0, (struct sockaddr *)&from, sizeof from);
    } else if (pkt.type == U_ENUM_REPLY && r == sizeof pkt && dp->role != ROLE_HOST) {
        /* Connect where the reply came from, not to pkt.port: the host listens on the same
         * port for UDP and TCP, and behind port forwarding only the outside port works. */
        add_found(dp, &pkt.sess, from, "udp");
    }
}

static DWORD WINAPI net_thread(void *arg)
{
    DP *dp = arg;
    DWORD last_stats = GetTickCount();
    while (!dp->stop) {
        if (GetTickCount() - last_stats > 30000) {
            last_stats = GetTickCount();
            if (dp->role != ROLE_NONE)
                logf_("net: stats role=%d players=%d conns=%d sent=%ld received=%ld", dp->role, dp->nplayers, dp->nconns, dp->sent, dp->recvd);
        }
        fd_set rd; struct timeval tv = { 0, 50000 };
        FD_ZERO(&rd);
        EnterCriticalSection(&dp->cs);
        if (dp->udp != INVALID_SOCKET) FD_SET(dp->udp, &rd);
        if (dp->lsock != INVALID_SOCKET) FD_SET(dp->lsock, &rd);
        for (int i = 0; i < dp->nconns; i++) FD_SET(dp->conns[i].s, &rd);
        LeaveCriticalSection(&dp->cs);
        if (rd.fd_count == 0) { Sleep(50); continue; }
        if (select(0, &rd, NULL, NULL, &tv) <= 0) continue;

        EnterCriticalSection(&dp->cs);
        if (dp->udp != INVALID_SOCKET && FD_ISSET(dp->udp, &rd)) handle_udp(dp);
        if (dp->lsock != INVALID_SOCKET && FD_ISSET(dp->lsock, &rd)) {
            struct sockaddr_in a; int al = sizeof a;
            SOCKET s = accept(dp->lsock, (struct sockaddr *)&a, &al);
            if (s != INVALID_SOCKET) {
                if (dp->nconns < MAXCONNS) {
                    conn_init(&dp->conns[dp->nconns++], s);
                    logf_("net: connection from %s:%u", inet_ntoa(a.sin_addr), ntohs(a.sin_port));
                } else closesocket(s);
            }
        }
        for (int i = dp->nconns - 1; i >= 0; i--) {
            if (!FD_ISSET(dp->conns[i].s, &rd)) continue;
            if (conn_read(dp, &dp->conns[i])) continue;
            if (dp->role == ROLE_HOST) host_drop_conn(dp, i);
            else {
                logf_("net: connection to host lost");
                conn_close(&dp->conns[0]); dp->nconns = 0;
                if (dp->join_result == DP_OK) sys_session_lost(dp);
                else { dp->join_result = DPERR_CONNECTIONLOST; SetEvent(dp->welcome_evt); }
            }
        }
        LeaveCriticalSection(&dp->cs);
    }
    return 0;
}

/* Wait until s is readable/writable, up to ms. */
static int wait_sock(SOCKET s, int write, int ms)
{
    fd_set f, ex; struct timeval tv = { ms / 1000, (ms % 1000) * 1000 };
    FD_ZERO(&f); FD_SET(s, &f); FD_ZERO(&ex); FD_SET(s, &ex);
    return select(0, write ? NULL : &f, write ? &f : NULL, &ex, &tv) == 1 && FD_ISSET(s, &f);
}

/* One-shot TCP query to a typed address: connect, send F_ENUMQ, read F_ENUMR.
 * Runs in its own short-lived thread (holds a reference on dp). */
typedef struct Probe { DP *dp; struct sockaddr_in to; GUID app; } Probe;

static DWORD WINAPI probe_thread(void *arg)
{
    Probe *p = arg; DP *dp = p->dp;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    BYTE q[5 + sizeof(GUID)], buf[5 + sizeof(WORD) + sizeof(SessWire)];
    DWORD qlen = 1 + sizeof(GUID), got = 0;
    memcpy(q, &qlen, 4); q[4] = F_ENUMQ; memcpy(q + 5, &p->app, sizeof(GUID));
    set_nonblocking(s);
    if (connect(s, (struct sockaddr *)&p->to, sizeof p->to) == 0 || WSAGetLastError() == WSAEWOULDBLOCK) {
        if (wait_sock(s, 1, 3000) && send_all(s, q, sizeof q)) {
            while (got < sizeof buf && wait_sock(s, 0, 3000)) {
                int r = recv(s, (char *)buf + got, sizeof buf - got, 0);
                if (r <= 0) break;
                got += r;
            }
        }
    }
    closesocket(s);
    DWORD flen; memcpy(&flen, buf, 4);
    if (got == sizeof buf && buf[4] == F_ENUMR && flen == sizeof buf - 4) {
        SessWire sess; /* the announced port is ignored: the typed address is what worked */
        memcpy(&sess, buf + 5 + sizeof(WORD), sizeof sess);
        EnterCriticalSection(&dp->cs);
        add_found(dp, &sess, p->to, "tcp");
        LeaveCriticalSection(&dp->cs);
    }
    HeapFree(GetProcessHeap(), 0, p);
    InterlockedExchange(&dp->probing, 0);
    ((ULONG (WINAPI *)(DP *))dp->vtbl[2])(dp); /* Release */
    return 0;
}

static void start_probe(DP *dp, const struct sockaddr_in *to)
{
    if (InterlockedCompareExchange(&dp->probing, 1, 0) != 0) return;
    Probe *p = HeapAlloc(GetProcessHeap(), 0, sizeof *p);
    HANDLE t;
    p->dp = dp; p->to = *to; p->app = dp->sess.app;
    InterlockedIncrement(&dp->ref);
    if ((t = CreateThread(NULL, 0, probe_thread, p, 0, NULL))) CloseHandle(t);
    else { InterlockedDecrement(&dp->ref); InterlockedExchange(&dp->probing, 0); HeapFree(GetProcessHeap(), 0, p); }
}

static void send_enum_queries(DP *dp)
{
    EnumPkt q = { ENUM_MAGIC, U_ENUM_REQ, dp->sess.app, 0, {0} };
    struct sockaddr_in to;
    char hosts[512], *tok;
    if (dp->inet[0]) {
        if (resolve(dp->inet, &to, dp->port)) {
            sendto(dp->udp, (char *)&q, sizeof q, 0, (struct sockaddr *)&to, sizeof to);
            start_probe(dp, &to);
        } else logf_("net: cannot resolve \"%s\"", dp->inet);
        return;
    }
    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET; to.sin_port = htons(dp->port);
    to.sin_addr.s_addr = INADDR_BROADCAST;
    sendto(dp->udp, (char *)&q, sizeof q, 0, (struct sockaddr *)&to, sizeof to);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sendto(dp->udp, (char *)&q, sizeof q, 0, (struct sockaddr *)&to, sizeof to);
    if (cfg_str("hosts", NULL, hosts, sizeof hosts))
        for (tok = strtok(hosts, ",; "); tok; tok = strtok(NULL, ",; "))
            if (resolve(tok, &to, dp->port)) sendto(dp->udp, (char *)&q, sizeof q, 0, (struct sockaddr *)&to, sizeof to);
}

/* The game ignores a failed Host and just stays in the menu: tell the player why. */
static void host_failed_box(WORD port, int err)
{
    char msg[512];
    if (err == WSAEADDRINUSE || err == 0)
        snprintf(msg, sizeof msg,
                 "Cannot host: port %u is already used by another program on this computer "
                 "(or another copy of Darkest Hour is hosting).\n\n"
                 "Close that program, or choose another Host port in Darkest Hour Manager "
                 "(or port= in dhnet.ini). Players who join then type your IP followed by :port.", port);
    else
        snprintf(msg, sizeof msg, "Cannot host on port %u (network error %d).\n\nSee dhnet.log in the game folder.", port, err);
    MessageBoxA(NULL, msg, "Darkest Hour Net", MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
}

static SOCKET make_udp(WORD port)
{
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    BOOL one = TRUE;
    struct sockaddr_in a = { 0 };
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, (char *)&one, sizeof one);
    a.sin_family = AF_INET; a.sin_port = htons(port);
    if (bind(s, (struct sockaddr *)&a, sizeof a) != 0) {
        logf_("net: UDP bind to port %u failed (err %d)", port, WSAGetLastError());
        closesocket(s); return INVALID_SOCKET;
    }
    set_nonblocking(s);
    return s;
}

static void net_stop_session(DP *dp)
{
    EnterCriticalSection(&dp->cs);
    if (dp->role == ROLE_CLIENT && dp->local_id && dp->nconns)
        conn_send(dp, &dp->conns[0], F_PLAYER_DEL, &dp->local_id, sizeof dp->local_id, NULL, 0);
    for (int i = 0; i < dp->nconns; i++) conn_close(&dp->conns[i]);
    dp->nconns = 0;
    if (dp->lsock != INVALID_SOCKET) { closesocket(dp->lsock); dp->lsock = INVALID_SOCKET; }
    if (dp->role == ROLE_HOST && dp->udp != INVALID_SOCKET) { /* rebind ephemeral for future enumeration */
        closesocket(dp->udp); dp->udp = make_udp(0);
    }
    dp->role = ROLE_NONE; dp->nplayers = 0; dp->local_id = 0; dp->local_event = NULL;
    dp->selsize = 0;
    queue_clear(dp);
    LeaveCriticalSection(&dp->cs);
}

/* ---------- IDirectPlay4A ---------- */

#define LOGCALL(fmt, ...) logf_("DP::" fmt, ##__VA_ARGS__)

static HRESULT WINAPI dp_QueryInterface(DP *dp, REFIID riid, void **out)
{
    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IDirectPlay2) || IsEqualGUID(riid, &IID_IDirectPlay2A) ||
        IsEqualGUID(riid, &IID_IDirectPlay3) || IsEqualGUID(riid, &IID_IDirectPlay3A) ||
        IsEqualGUID(riid, &IID_IDirectPlay4) || IsEqualGUID(riid, &IID_IDirectPlay4A)) {
        *out = dp; InterlockedIncrement(&dp->ref); return S_OK;
    }
    char g[40]; guid_str(riid, g); LOGCALL("QueryInterface(%s) -> E_NOINTERFACE", g);
    *out = NULL; return E_NOINTERFACE;
}

static ULONG WINAPI dp_AddRef(DP *dp) { return InterlockedIncrement(&dp->ref); }

static ULONG WINAPI dp_Release(DP *dp)
{
    ULONG r = InterlockedDecrement(&dp->ref);
    if (r) return r;
    LOGCALL("Release: destroying (sent %ld, received %ld messages)", dp->sent, dp->recvd);
    net_stop_session(dp);
    dp->stop = 1;
    if (dp->thread) { WaitForSingleObject(dp->thread, 2000); CloseHandle(dp->thread); }
    if (dp->udp != INVALID_SOCKET) closesocket(dp->udp);
    if (dp->welcome_evt) CloseHandle(dp->welcome_evt);
    DeleteCriticalSection(&dp->cs);
    if (g_active == dp) g_active = NULL;
    HeapFree(GetProcessHeap(), 0, dp);
    return 0;
}

static const GUID DPAID_TotalSize_ = { 0x1318f560, 0x912c, 0x11d0, { 0x9d, 0xaa, 0x00, 0xa0, 0xc9, 0x0a, 0x43, 0xcb } };

static HRESULT WINAPI dp_EnumConnections(DP *dp, LPCGUID app, LPDPENUMCONNECTIONSCALLBACK cb, void *ctx, DWORD flags)
{
    /* One connection: TCP/IP. Address = [TotalSize][ServiceProvider=TCPIP]. */
    BYTE addr[24 + 36]; DWORD total = sizeof addr, gsz = sizeof(GUID);
    DPNAME name = { sizeof(DPNAME), 0, { 0 }, { 0 } };
    name.lpszShortNameA = "Internet TCP/IP Connection For DirectPlay (dhnet)";
    memcpy(addr, &DPAID_TotalSize_, 16); memcpy(addr + 16, "\x04\0\0\0", 4); memcpy(addr + 20, &total, 4);
    memcpy(addr + 24, &DPAID_ServiceProvider, 16); memcpy(addr + 40, &gsz, 4); memcpy(addr + 44, &DPSPGUID_TCPIP, 16);
    LOGCALL("EnumConnections(flags=%08lx)", flags);
    (void)app; (void)dp;
    if (!cb) return DPERR_INVALIDPARAMS;
    cb(&DPSPGUID_TCPIP, addr, total, &name, DPCONNECTION_DIRECTPLAY, ctx);
    return DP_OK;
}

static HRESULT WINAPI dp_InitializeConnection(DP *dp, void *conn, DWORD flags)
{
    const BYTE *p = conn, *end;
    DWORD total;
    int tcpip = 0;
    if (!conn || IsBadReadPtr(conn, 24)) return DPERR_INVALIDPARAMS;
    if (dp->initialized) return DPERR_ALREADYINITIALIZED;
    memcpy(&total, p + 20, 4);
    end = p + total;
    dp->inet[0] = 0;
    for (p += 24; p + 20 <= end;) {
        const GUID *g = (const GUID *)p; DWORD sz; memcpy(&sz, p + 16, 4);
        const BYTE *d = p + 20;
        if (IsEqualGUID(g, &DPAID_ServiceProvider) && sz == 16) tcpip = IsEqualGUID((const GUID *)d, &DPSPGUID_TCPIP);
        else if (IsEqualGUID(g, &DPAID_INet)) lstrcpynA(dp->inet, (const char *)d, min(sz + 1, sizeof dp->inet));
        else if (IsEqualGUID(g, &DPAID_INetPort) && sz == 2) dp->port = *(const WORD *)d;
        p = d + sz;
    }
    LOGCALL("InitializeConnection(inet=\"%s\", tcpip=%d, flags=%08lx) port=%u", dp->inet, tcpip, flags, dp->port);
    if (!tcpip) return DPERR_UNAVAILABLE;
    if (!net_start()) return DPERR_GENERIC;
    dp->udp = make_udp(0);
    if (dp->udp == INVALID_SOCKET) return DPERR_GENERIC;
    dp->initialized = 1;
    dp->thread = CreateThread(NULL, 0, net_thread, dp, 0, NULL);
    return DP_OK;
}

static HRESULT WINAPI dp_EnumSessions(DP *dp, LPDPSESSIONDESC2 filter, DWORD timeout, LPDPENUMSESSIONSCALLBACK2 cb, void *ctx, DWORD flags)
{
    Found snap[MAXFOUND]; int n = 0;
    if (g_trace) LOGCALL("EnumSessions(timeout=%lu, flags=%08lx)", timeout, flags);
    if (!dp->initialized) return DPERR_UNINITIALIZED;
    if (!cb || !filter) return DPERR_INVALIDPARAMS;
    if (flags & DPENUMSESSIONS_STOPASYNC) return DP_OK;
    EnterCriticalSection(&dp->cs);
    dp->sess.app = filter->guidApplication;
    if (GetTickCount() - dp->last_query > 1000) { send_enum_queries(dp); dp->last_query = GetTickCount(); }
    LeaveCriticalSection(&dp->cs);
    if (!(flags & DPENUMSESSIONS_ASYNC)) Sleep(timeout ? min(timeout, 5000) : 1000);
    EnterCriticalSection(&dp->cs);
    for (int i = 0; i < dp->nfound; i++)
        if (GetTickCount() - dp->found[i].seen < 5000) snap[n++] = dp->found[i];
    LeaveCriticalSection(&dp->cs);
    for (int i = 0; i < n; i++) {
        DPSESSIONDESC2 d; DWORD to = timeout;
        if (!(flags & DPENUMSESSIONS_ALL) && (snap[i].sess.flags & (DPSESSION_JOINDISABLED | DPSESSION_NEWPLAYERSDISABLED))) continue;
        if (!IsEqualGUID(&snap[i].sess.app, &filter->guidApplication) && !IsEqualGUID(&filter->guidApplication, &GUID_NULL)) continue;
        fill_desc(&snap[i].sess, &d);
        d.lpszSessionNameA = snap[i].sess.name;
        if (!cb(&d, &to, 0, ctx)) return DP_OK;
    }
    { DWORD to = timeout; cb(NULL, &to, DPESC_TIMEDOUT, ctx); }
    return DP_OK;
}

static HRESULT WINAPI dp_Open(DP *dp, LPDPSESSIONDESC2 sd, DWORD flags)
{
    char g[40];
    if (!dp->initialized) return DPERR_UNINITIALIZED;
    if (!sd) return DPERR_INVALIDPARAMS;
    if (dp->role != ROLE_NONE) return DPERR_ALREADYINITIALIZED;
    if (flags & DPOPEN_CREATE) {
        SessWire *s = &dp->sess;
        memset(s, 0, sizeof *s);
        s->flags = sd->dwFlags; s->app = sd->guidApplication; s->max = sd->dwMaxPlayers ? sd->dwMaxPlayers : MAXPLAYERS;
        s->user[0] = sd->dwUser1; s->user[1] = sd->dwUser2; s->user[2] = sd->dwUser3; s->user[3] = sd->dwUser4;
        copy_name(s->name, sd->lpszSessionNameA);
        CoCreateGuid(&s->inst);
        EnterCriticalSection(&dp->cs);
        if (dp->udp != INVALID_SOCKET) closesocket(dp->udp);
        dp->udp = make_udp(dp->port);
        dp->lsock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        struct sockaddr_in a = { 0 }; a.sin_family = AF_INET; a.sin_port = htons(dp->port);
        BOOL one = TRUE; setsockopt(dp->lsock, SOL_SOCKET, SO_REUSEADDR, (char *)&one, sizeof one);
        int ok = dp->udp != INVALID_SOCKET && bind(dp->lsock, (struct sockaddr *)&a, sizeof a) == 0 && listen(dp->lsock, 8) == 0;
        if (ok) set_nonblocking(dp->lsock);
        if (!ok) {
            int err = WSAGetLastError();
            WORD port = dp->port;
            logf_("net: cannot listen on port %u (err %d)", port, err);
            if (dp->lsock != INVALID_SOCKET) closesocket(dp->lsock);
            dp->lsock = INVALID_SOCKET;
            if (dp->udp == INVALID_SOCKET) dp->udp = make_udp(0);
            LeaveCriticalSection(&dp->cs);
            host_failed_box(port, err);
            return DPERR_CANNOTCREATESERVER;
        }
        dp->role = ROLE_HOST;
        LeaveCriticalSection(&dp->cs);
        guid_str(&s->inst, g);
        LOGCALL("Open(CREATE) hosting \"%s\" inst=%s port=%u max=%lu flags=%08lx", s->name, g, dp->port, s->max, s->flags);
        return DP_OK;
    }
    /* join */
    Found f; int i;
    EnterCriticalSection(&dp->cs);
    for (i = 0; i < dp->nfound; i++) if (IsEqualGUID(&dp->found[i].sess.inst, &sd->guidInstance)) break;
    if (i < dp->nfound) f = dp->found[i];
    LeaveCriticalSection(&dp->cs);
    guid_str(&sd->guidInstance, g);
    if (i == dp->nfound) { LOGCALL("Open(JOIN %s): unknown session", g); return DPERR_NOSESSIONS; }
    LOGCALL("Open(JOIN %s) connecting to %s:%u", g, inet_ntoa(f.addr.sin_addr), ntohs(f.addr.sin_port));
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (connect(s, (struct sockaddr *)&f.addr, sizeof f.addr) != 0) {
        logf_("net: connect failed (err %d)", WSAGetLastError());
        closesocket(s); return DPERR_CONNECTIONLOST;
    }
    EnterCriticalSection(&dp->cs);
    dp->role = ROLE_CLIENT;
    dp->join_result = S_FALSE;
    ResetEvent(dp->welcome_evt);
    conn_init(&dp->conns[0], s); dp->nconns = 1;
    conn_send(dp, &dp->conns[0], F_JOIN, &sd->guidInstance, sizeof(GUID), NULL, 0);
    LeaveCriticalSection(&dp->cs);
    if (WaitForSingleObject(dp->welcome_evt, 10000) != WAIT_OBJECT_0) dp->join_result = DPERR_TIMEOUT;
    if (dp->join_result != DP_OK) {
        LOGCALL("Open(JOIN) failed: %08lx", dp->join_result);
        HRESULT hr = dp->join_result;
        net_stop_session(dp);
        return hr;
    }
    LOGCALL("Open(JOIN) ok: \"%s\", %d players", dp->sess.name, dp->nplayers);
    return DP_OK;
}

static HRESULT WINAPI dp_Close(DP *dp)
{
    LOGCALL("Close (role %d, sent %ld, received %ld)", dp->role, dp->sent, dp->recvd);
    if (dp->role == ROLE_NONE) return DPERR_NOCONNECTION;
    net_stop_session(dp);
    return DP_OK;
}

static HRESULT WINAPI dp_CreatePlayer(DP *dp, LPDPID id, LPDPNAME name, HANDLE evt, void *data, DWORD dsize, DWORD flags)
{
    PlayerWire w;
    if (!id) return DPERR_INVALIDPARAMS;
    if (dp->role == ROLE_NONE) return DPERR_INVALIDPARAMS;
    EnterCriticalSection(&dp->cs);
    if (dp->local_id || dp->nplayers >= MAXPLAYERS) { LeaveCriticalSection(&dp->cs); return DPERR_CANTCREATEPLAYER; }
    Player *pl = &dp->players[dp->nplayers++];
    memset(pl, 0, sizeof *pl);
    pl->id = new_dpid(); pl->local = 1;
    copy_name(pl->name, name && !IsBadReadPtr(name, sizeof *name) ? name->lpszShortNameA : NULL);
    dp->local_id = pl->id; dp->local_event = evt;
    w.id = pl->id; w.flags = flags; memcpy(w.name, pl->name, NAMELEN);
    if (dp->role == ROLE_HOST) {
        dp->sess.cur = dp->nplayers;
        for (int i = 0; i < dp->nconns; i++) conn_send(dp, &dp->conns[i], F_PLAYER_ADD, &w, sizeof w, NULL, 0);
    } else if (dp->nconns) {
        conn_send(dp, &dp->conns[0], F_PLAYER_ADD, &w, sizeof w, NULL, 0);
    }
    *id = pl->id;
    LeaveCriticalSection(&dp->cs);
    LOGCALL("CreatePlayer(\"%s\") = %08lx event=%p", w.name, w.id, evt);
    (void)data; (void)dsize;
    return DP_OK;
}

static HRESULT WINAPI dp_DestroyPlayer(DP *dp, DPID id)
{
    LOGCALL("DestroyPlayer(%08lx)", id);
    EnterCriticalSection(&dp->cs);
    if (id != dp->local_id || !id) { LeaveCriticalSection(&dp->cs); return DPERR_INVALIDPLAYER; }
    if (dp->role == ROLE_HOST) for (int i = 0; i < dp->nconns; i++) conn_send(dp, &dp->conns[i], F_PLAYER_DEL, &id, sizeof id, NULL, 0);
    else if (dp->nconns) conn_send(dp, &dp->conns[0], F_PLAYER_DEL, &id, sizeof id, NULL, 0);
    remove_player(dp, id); dp->local_id = 0; dp->local_event = NULL;
    LeaveCriticalSection(&dp->cs);
    return DP_OK;
}

static HRESULT WINAPI dp_EnumPlayers(DP *dp, LPGUID inst, LPDPENUMPLAYERSCALLBACK2 cb, void *ctx, DWORD flags)
{
    Player snap[MAXPLAYERS]; int n;
    if (g_trace) LOGCALL("EnumPlayers(flags=%08lx)", flags);
    if (!cb) return DPERR_INVALIDPARAMS;
    if (inst) return DPERR_UNSUPPORTED; /* players of a non-joined session: not used by the game */
    EnterCriticalSection(&dp->cs);
    n = dp->nplayers; memcpy(snap, dp->players, n * sizeof *snap);
    LeaveCriticalSection(&dp->cs);
    for (int i = 0; i < n; i++) {
        if ((flags & DPENUMPLAYERS_LOCAL) && !snap[i].local) continue;
        if ((flags & DPENUMPLAYERS_REMOTE) && snap[i].local) continue;
        if (flags & (DPENUMPLAYERS_GROUP | DPENUMPLAYERS_SERVERPLAYER | DPENUMPLAYERS_SPECTATOR)) continue;
        DPNAME nm = { sizeof(DPNAME), 0, { 0 }, { 0 } };
        nm.lpszShortNameA = snap[i].name;
        if (!cb(snap[i].id, DPPLAYERTYPE_PLAYER, &nm, snap[i].local ? DPENUMPLAYERS_LOCAL : DPENUMPLAYERS_REMOTE, ctx)) break;
    }
    return DP_OK;
}

static HRESULT WINAPI dp_Send(DP *dp, DPID from, DPID to, DWORD flags, void *data, DWORD size)
{
    if (g_trace) { LOGCALL("Send(%08lx -> %08lx, flags %08lx, %lu bytes)", from, to, flags, size); hexdump("data", data, size); }
    if (dp->role == ROLE_NONE) return DPERR_NOCONNECTION;
    if (!data && size) return DPERR_INVALIDPARAMS;
    if (from != dp->local_id) return DPERR_INVALIDPLAYER;
    InterlockedIncrement(&dp->sent);
    if (dp->role == ROLE_HOST) host_note_selection(dp, data, size);
    EnterCriticalSection(&dp->cs);
    if (dp->role == ROLE_HOST) host_route(dp, from, to, flags, data, size, NULL);
    else if (dp->nconns) {
        DataHdr h = { from, to, flags };
        conn_send(dp, &dp->conns[0], F_DATA, &h, sizeof h, data, size);
    }
    LeaveCriticalSection(&dp->cs);
    return DP_OK;
}

static HRESULT WINAPI dp_SendEx(DP *dp, DPID from, DPID to, DWORD flags, void *data, DWORD size,
                                DWORD prio, DWORD timeout, void *mctx, LPDWORD msgid)
{
    (void)prio; (void)timeout; (void)mctx;
    if (msgid) *msgid = 0;
    return dp_Send(dp, from, to, flags & ~(DPSEND_ASYNC | DPSEND_NOSENDCOMPLETEMSG), data, size);
}

static HRESULT WINAPI dp_Receive(DP *dp, LPDPID from, LPDPID to, DWORD flags, void *buf, LPDWORD size)
{
    Msg *m, *prev = NULL;
    if (g_trace > 1) LOGCALL("Receive(flags=%08lx)", flags);
    if (!size || !from || !to) return DPERR_INVALIDPARAMS;
    EnterCriticalSection(&dp->cs);
    for (m = dp->qhead; m; prev = m, m = m->next) {
        if ((flags & DPRECEIVE_TOPLAYER) && m->to != *to) continue;
        if ((flags & DPRECEIVE_FROMPLAYER) && m->from != *from) continue;
        break;
    }
    if (!m) { LeaveCriticalSection(&dp->cs); return DPERR_NOMESSAGES; }
    if (!buf || *size < m->size) { *size = m->size; LeaveCriticalSection(&dp->cs); return DPERR_BUFFERTOOSMALL; }
    memcpy(buf, m->data, m->size);
    for (int i = 0; i < m->nfix; i++) { DWORD *f = (DWORD *)((BYTE *)buf + m->fix[i]); if (*f) *f += (DWORD)buf; }
    *from = m->from; *to = m->to; *size = m->size;
    if (!(flags & DPRECEIVE_PEEK)) {
        if (prev) prev->next = m->next; else dp->qhead = m->next;
        if (dp->qtail == m) dp->qtail = prev;
        if (g_trace || m->from == DPID_SYSMSG) {
            LOGCALL("Receive(%08lx -> %08lx, %lu bytes)%s", m->from, m->to, m->size, m->from == DPID_SYSMSG ? " [system]" : "");
            if (m->from == DPID_SYSMSG) hexdump("data", buf, m->size);
        }
        HeapFree(GetProcessHeap(), 0, m);
    }
    LeaveCriticalSection(&dp->cs);
    return DP_OK;
}

static HRESULT WINAPI dp_GetMessageCount(DP *dp, DPID id, LPDWORD count)
{
    DWORD n = 0;
    if (!count) return DPERR_INVALIDPARAMS;
    EnterCriticalSection(&dp->cs);
    for (Msg *m = dp->qhead; m; m = m->next) if (!id || m->to == id) n++;
    LeaveCriticalSection(&dp->cs);
    *count = n;
    return DP_OK;
}

static HRESULT WINAPI dp_GetSessionDesc(DP *dp, void *buf, LPDWORD size)
{
    LOGCALL("GetSessionDesc(buf=%p, size=%p)", buf, (void *)size);
    if (!size) return DPERR_INVALIDPARAMS;
    if (dp->role == ROLE_NONE) return DPERR_NOCONNECTION;
    DWORD nl = strlen(dp->sess.name) + 1, need = sizeof(DPSESSIONDESC2) + nl;
    if (!buf || *size < need) { *size = need; return DPERR_BUFFERTOOSMALL; }
    DPSESSIONDESC2 *d = buf;
    fill_desc(&dp->sess, d);
    d->lpszSessionNameA = (char *)buf + sizeof *d;
    memcpy(d->lpszSessionNameA, dp->sess.name, nl);
    *size = need;
    return DP_OK;
}

static HRESULT WINAPI dp_SetSessionDesc(DP *dp, LPDPSESSIONDESC2 sd, DWORD flags)
{
    (void)flags;
    LOGCALL("SetSessionDesc(role %d)", dp->role);
    if (dp->role == ROLE_NONE) return DPERR_NOCONNECTION;
    if (dp->role != ROLE_HOST) return DPERR_ACCESSDENIED;
    if (!sd) return DPERR_INVALIDPARAMS;
    EnterCriticalSection(&dp->cs);
    dp->sess.flags = sd->dwFlags;
    if (sd->dwMaxPlayers) dp->sess.max = sd->dwMaxPlayers;
    dp->sess.user[0] = sd->dwUser1; dp->sess.user[1] = sd->dwUser2; dp->sess.user[2] = sd->dwUser3; dp->sess.user[3] = sd->dwUser4;
    if (sd->lpszSessionNameA) copy_name(dp->sess.name, sd->lpszSessionNameA);
    for (int i = 0; i < dp->nconns; i++) conn_send(dp, &dp->conns[i], F_SESSDESC, &dp->sess, sizeof dp->sess, NULL, 0);
    sys_set_session_desc(dp);
    LeaveCriticalSection(&dp->cs);
    LOGCALL("SetSessionDesc(flags=%08lx, max=%lu, name=\"%s\")", dp->sess.flags, dp->sess.max, dp->sess.name);
    return DP_OK;
}

static HRESULT WINAPI dp_GetPlayerName(DP *dp, DPID id, void *buf, LPDWORD size)
{
    if (!size) return DPERR_INVALIDPARAMS;
    EnterCriticalSection(&dp->cs);
    Player *pl = find_player(dp, id);
    if (!pl) { LeaveCriticalSection(&dp->cs); return DPERR_INVALIDPLAYER; }
    DWORD nl = strlen(pl->name) + 1, need = sizeof(DPNAME) + nl;
    if (!buf || *size < need) { *size = need; LeaveCriticalSection(&dp->cs); return DPERR_BUFFERTOOSMALL; }
    DPNAME *n = buf; memset(n, 0, sizeof *n); n->dwSize = sizeof *n;
    n->lpszShortNameA = (char *)buf + sizeof *n; memcpy(n->lpszShortNameA, pl->name, nl);
    *size = need;
    LeaveCriticalSection(&dp->cs);
    return DP_OK;
}

/* Stubs for everything else, with the correct stdcall argument count. */
#define NET_STUB(idx, name, n)                                              \
    static HRESULT WINAPI stub_dp_##name(DP *dp P##n)                       \
    { (void)dp; logf_("DP::" #name " UNIMPLEMENTED"); return DPERR_UNSUPPORTED; }
DP_METHODS(NET_STUB)
#define NET_LSTUB(idx, name, n)                                             \
    static HRESULT WINAPI stub_lobby_##name(Lobby *lb P##n)                 \
    { (void)lb; logf_("Lobby::" #name " UNIMPLEMENTED"); return DPERR_UNSUPPORTED; }
LOBBY_METHODS(NET_LSTUB)

/* ---------- IDirectPlayLobby3A ---------- */

static HRESULT WINAPI lobby_QueryInterface(Lobby *lb, REFIID riid, void **out)
{
    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IDirectPlayLobby) || IsEqualGUID(riid, &IID_IDirectPlayLobbyA) ||
        IsEqualGUID(riid, &IID_IDirectPlayLobby2) || IsEqualGUID(riid, &IID_IDirectPlayLobby2A) ||
        IsEqualGUID(riid, &IID_IDirectPlayLobby3) || IsEqualGUID(riid, &IID_IDirectPlayLobby3A)) {
        *out = lb; InterlockedIncrement(&lb->ref); return S_OK;
    }
    *out = NULL; return E_NOINTERFACE;
}
static ULONG WINAPI lobby_AddRef(Lobby *lb) { return InterlockedIncrement(&lb->ref); }
static ULONG WINAPI lobby_Release(Lobby *lb)
{
    ULONG r = InterlockedDecrement(&lb->ref);
    if (!r) HeapFree(GetProcessHeap(), 0, lb);
    return r;
}

/* Address = [DPAID_TotalSize, 4, total] followed by {guid, size, data} per element. */
static HRESULT WINAPI lobby_CreateCompoundAddress(Lobby *lb, LPCDPCOMPOUNDADDRESSELEMENT el, DWORD count, void *out, LPDWORD size)
{
    DWORD total = 24, i;
    (void)lb;
    if (!el || !count || !size) return DPERR_INVALIDPARAMS;
    for (i = 0; i < count; i++) total += 20 + el[i].dwDataSize;
    if (!out || *size < total) { *size = total; return DPERR_BUFFERTOOSMALL; }
    BYTE *p = out;
    DWORD four = 4;
    memcpy(p, &DPAID_TotalSize_, 16); memcpy(p + 16, &four, 4); memcpy(p + 20, &total, 4); p += 24;
    for (i = 0; i < count; i++) {
        memcpy(p, &el[i].guidDataType, 16); memcpy(p + 16, &el[i].dwDataSize, 4);
        memcpy(p + 20, el[i].lpData, el[i].dwDataSize);
        p += 20 + el[i].dwDataSize;
    }
    *size = total;
    return DP_OK;
}

/* ---------- vtables, factory ---------- */

static void init_net_vtables(void)
{
    static int done;
    if (done) return;
    done = 1;
#define NET_SLOT(idx, name, n) g_net_dp_vtbl[idx] = (void *)stub_dp_##name;
#define NET_LSLOT(idx, name, n) g_net_lobby_vtbl[idx] = (void *)stub_lobby_##name;
    DP_METHODS(NET_SLOT)
    LOBBY_METHODS(NET_LSLOT)
    g_net_dp_vtbl[0] = (void *)dp_QueryInterface;
    g_net_dp_vtbl[1] = (void *)dp_AddRef;
    g_net_dp_vtbl[2] = (void *)dp_Release;
    g_net_dp_vtbl[4] = (void *)dp_Close;
    g_net_dp_vtbl[6] = (void *)dp_CreatePlayer;
    g_net_dp_vtbl[9] = (void *)dp_DestroyPlayer;
    g_net_dp_vtbl[12] = (void *)dp_EnumPlayers;
    g_net_dp_vtbl[13] = (void *)dp_EnumSessions;
    g_net_dp_vtbl[17] = (void *)dp_GetMessageCount;
    g_net_dp_vtbl[21] = (void *)dp_GetPlayerName;
    g_net_dp_vtbl[22] = (void *)dp_GetSessionDesc;
    g_net_dp_vtbl[24] = (void *)dp_Open;
    g_net_dp_vtbl[25] = (void *)dp_Receive;
    g_net_dp_vtbl[26] = (void *)dp_Send;
    g_net_dp_vtbl[31] = (void *)dp_SetSessionDesc;
    g_net_dp_vtbl[35] = (void *)dp_EnumConnections;
    g_net_dp_vtbl[38] = (void *)dp_InitializeConnection;
    g_net_dp_vtbl[49] = (void *)dp_SendEx;
    g_net_lobby_vtbl[0] = (void *)lobby_QueryInterface;
    g_net_lobby_vtbl[1] = (void *)lobby_AddRef;
    g_net_lobby_vtbl[2] = (void *)lobby_Release;
    g_net_lobby_vtbl[14] = (void *)lobby_CreateCompoundAddress;
}

static HRESULT create_dp(REFIID riid, void **out)
{
    DP *dp = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *dp);
    dp->vtbl = g_net_dp_vtbl; dp->ref = 1;
    InitializeCriticalSection(&dp->cs);
    dp->udp = dp->lsock = INVALID_SOCKET;
    dp->port = (WORD)cfg_dword("port", 2300);
    dp->welcome_evt = CreateEventA(NULL, FALSE, FALSE, NULL);
    g_trace = cfg_dword("trace", 0);
    g_active = dp;
    HRESULT hr = dp_QueryInterface(dp, riid, out);
    dp_Release(dp);
    return hr;
}

static HRESULT create_lobby(REFIID riid, void **out)
{
    Lobby *lb = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *lb);
    lb->vtbl = g_net_lobby_vtbl; lb->ref = 1;
    HRESULT hr = lobby_QueryInterface(lb, riid, out);
    lobby_Release(lb);
    return hr;
}

typedef struct NetFactory { const IClassFactoryVtbl *vtbl; int lobby; } NetFactory;

static HRESULT WINAPI nf_QueryInterface(IClassFactory *This, REFIID riid, void **out)
{
    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IClassFactory)) { *out = This; return S_OK; }
    *out = NULL; return E_NOINTERFACE;
}
static ULONG WINAPI nf_AddRef(IClassFactory *This) { (void)This; return 2; }
static ULONG WINAPI nf_Release(IClassFactory *This) { (void)This; return 1; }
static HRESULT WINAPI nf_CreateInstance(IClassFactory *This, IUnknown *outer, REFIID riid, void **out)
{
    char g[40];
    if (outer) return CLASS_E_NOAGGREGATION;
    HRESULT hr = ((NetFactory *)This)->lobby ? create_lobby(riid, out) : create_dp(riid, out);
    guid_str(riid, g);
    logf_("net CreateInstance(%s, riid=%s) = %08lx", ((NetFactory *)This)->lobby ? "lobby" : "directplay", g, hr);
    return hr;
}
static HRESULT WINAPI nf_LockServer(IClassFactory *This, BOOL lock) { (void)This; (void)lock; return S_OK; }
static const IClassFactoryVtbl nf_vtbl = { nf_QueryInterface, nf_AddRef, nf_Release, nf_CreateInstance, nf_LockServer };
static NetFactory g_dp_factory = { &nf_vtbl, 0 }, g_lobby_factory = { &nf_vtbl, 1 };

HRESULT net_get_class_object(REFCLSID rclsid, REFIID riid, void **out)
{
    init_net_vtables();
    if (IsEqualGUID(rclsid, &CLSID_DirectPlay)) return nf_QueryInterface((IClassFactory *)&g_dp_factory, riid, out);
    if (IsEqualGUID(rclsid, &CLSID_DirectPlayLobby)) return nf_QueryInterface((IClassFactory *)&g_lobby_factory, riid, out);
    return CLASS_E_CLASSNOTAVAILABLE;
}

void net_shutdown(void)
{
    /* Process exit: the OS reclaims sockets; just stop the thread from touching freed state. */
    if (g_active) g_active->stop = 1;
}
