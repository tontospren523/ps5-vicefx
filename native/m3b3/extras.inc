/* extras.inc - the EXTRAS page on the console (extras.h has its rows, its rules and the credits). Included by menu.inc
 * after menu_lk.inc.
 *
 * Who runs what:
 *   the pad thread (menu_pad_hook, under the pad lock)  the page's presses; the steering curve on the bytes the game is
 *                                                       about to get, while the player sits in a vehicle
 *   the worker (ex_poll, from menu_poll twice a second)  the switches, the recording block given back or put in again,
 *                                                       the page's texts and the log
 *   the housekeeping thread (ex_hk_tick)                the water shaders: looked for a few MiB at a time, off the frame
 *                                                       path and through a pipe (ex_pipe_copy: memory that goes away
 *                                                       cannot end the game), then their eight bytes written and
 *                                                       looked at every 15 s
 *   the game's threads                                  its two recording calls, through our hooks
 * Log lines start with "extras:" (ps5-worker.txt). */
#include "extras.h"

#define EX_LOG "/data/viceFx/ps5-framegen-logs/ps5-worker.txt"
/* 01.002.001's places (GB() gives the running build's) */
#define EX_VA_PLAYER 0xdcdbcb0ull /* the player's ped (wl_subject.h's WLS_VA_PLAYER) */
#define EX_VA_STRIDE 0xdcece4cull /* component slots a ped */
#define EX_VA_TABLE 0xdcece58ull  /* the slots' table */
#define EX_VA_POOLS 0xdcece68ull  /* the components' pools */
#define EX_VA_PAD0 0xe063630ull   /* the game's pad 0 */
#define EX_VA_PROHIBIT 0xa3ead40ull /* GOT: sceShareFeatureProhibit */
#define EX_VA_PERMIT 0xa3ead38ull   /* GOT: sceShareFeaturePermit */
#define EX_VA_RECMASK 0xe428b20ull  /* the features the game stops in a scene (its own setting) */

extern "C" void ps5vk_flush_cpu_cache(const void *address, size_t bytes); /* the driver's */

static ex_vals g_ex = {0, 0, 0};                            /* the page's values (the pad lock) */
static ex_page_state g_ex_ps = {EX_W_OFF, false, false};    /* what the page shows besides them (the pad lock) */
static volatile uint32_t g_ex_rev = 0;                      /* bumped at every press */
static uint32_t g_ex_rev_done = 0;                          /* the worker's */
static ex_back g_ex_back = {0, 0};                          /* where Circle goes (the pad lock) */

/* ---- memory that may not be there ---- */
struct ex_maps /* the mappings one look has asked about: one thread's */
{
    uint64_t start[4], end[4];
    uint32_t prot[4];
    int n;
};
static uint32_t ex_prot(ex_maps *m, uint64_t a, uint64_t n)
{
    if (!sceKernelQueryMemoryProtection || a < 0x10000ull || a >= 0x0000800000000000ull)
        return 0;
    for (int i = 0; i < m->n; i++)
        if (m->start[i] <= a && a < m->end[i])
            return n <= m->end[i] - a ? m->prot[i] : 0u;
    void *s = nullptr, *e = nullptr;
    uint32_t p = 0;
    if (sceKernelQueryMemoryProtection((void *)(uintptr_t)a, &s, &e, &p) != 0)
        return 0;
    const uint64_t s0 = (uint64_t)(uintptr_t)s, e0 = (uint64_t)(uintptr_t)e;
    if (!(s0 <= a && a < e0))
        return 0;
    const int k = m->n < 4 ? m->n++ : 3;
    m->start[k] = s0, m->end[k] = e0, m->prot[k] = p;
    return n <= e0 - a ? p : 0u;
}
static bool ex_rd(void *ctx, uint64_t a, void *dst, uint32_t n)
{
    if (!(ex_prot((ex_maps *)ctx, a, n) & 1u))
        return false;
    memcpy(dst, (const void *)(uintptr_t)a, n);
    return true;
}

/* ---- smooth steering (the pad thread, under the pad lock) ---- */
static bool g_ex_steer_ok = false;            /* every place is known in this build */
static uint64_t g_ex_look_t = 0;              /* the last look at the player */
static bool g_ex_driving = false;
static int32_t g_ex_pad0 = -1;                /* the handle the game drives with */
static ex_dz g_ex_dz = {EX_DZ_INNER_DEF, EX_DZ_OUTER_DEF};
static volatile uint64_t g_ex_steered = 0;    /* reads the curve changed */
static volatile uint32_t g_ex_drives = 0;     /* times the player got into a vehicle */
static void ex_look(uint64_t now)
{
    ex_maps maps = {};
    const ex_mem m = {&maps, ex_rd};
    const uint64_t pad = GAME_BASE + GB(EX_VA_PAD0);
    float w[4] = {-1.0f, -1.0f, -1.0f, -1.0f};
    int32_t h = -1;
    g_ex_look_t = now;
    const bool ok = ex_get(m, pad + 0x5b0u, &h) && ex_get(m, pad + 0x470u, &w[0]) && ex_get(m, pad + 0x120u, &w[1]) &&
                    ex_get(m, pad + 0x478u, &w[2]) && ex_get(m, pad + 0x1d0u, &w[3]);
    const bool drive =
        ok && ex_in_vehicle(m, {GAME_BASE + GB(EX_VA_PLAYER), GAME_BASE + GB(EX_VA_STRIDE), GAME_BASE + GB(EX_VA_TABLE),
                                GAME_BASE + GB(EX_VA_POOLS)});
    if (ok)
        g_ex_pad0 = h, g_ex_dz = ex_dz_from(w[0], w[1], w[2], w[3]);
    if (drive && !g_ex_driving)
        g_ex_drives = g_ex_drives + 1u;
    g_ex_driving = drive;
}
/* the bytes of one good read, before the game gets them */
static void ex_pad_data(int32_t handle, uint8_t *d, uint64_t now)
{
    const int s = g_ex.steer;
    if (s <= EX_STEER_OFF || s >= EX_NSTEER || !g_ex_steer_ok)
        return;
    if (now < g_ex_look_t || TSC_NS(g_ex_look_t, now) > 100000000ull)
        ex_look(now);
    if (g_ex_driving && handle == g_ex_pad0 && ex_steer(&d[4], &d[5], EX_STEER_A[s], g_ex_dz))
        g_ex_steered = g_ex_steered + 1u;
}

/* ---- record everywhere: the game's two calls through us ---- */
typedef int32_t (*ex_share_fn)(uint32_t);
static ex_rec g_ex_rec = {0};
static volatile int g_ex_rec_on = 0;
static volatile uint32_t g_ex_rec_kept = 0; /* calls to stop recording that the system never got */
static ex_share_fn g_ex_prohibit = nullptr, g_ex_permit = nullptr;
static int32_t ex_prohibit_hook(uint32_t f)
{
    if (ex_rec_prohibit(&g_ex_rec, f, __atomic_load_n(&g_ex_rec_on, __ATOMIC_ACQUIRE)))
        return g_ex_prohibit(f);
    __atomic_add_fetch(&g_ex_rec_kept, 1u, __ATOMIC_ACQ_REL);
    return 0;
}
static int32_t ex_permit_hook(uint32_t f)
{
    ex_rec_permit(&g_ex_rec, f);
    return g_ex_permit(f);
}
static uint64_t ex_got_read(uint64_t va)
{
    const uint64_t v = gb_has((uint32_t)va) ? *(volatile uint64_t *)(uintptr_t)(GAME_BASE + GB(va)) : 0;
    return v && !(v >= GAME_BASE && v < GAME_BASE + GB(0xe7c8000ull)) ? v : 0; /* only a library's function */
}
static bool ex_got_write(uint64_t va, uint64_t fn)
{
    const uint64_t at = GAME_BASE + GB(va), page = at & ~0x3fffull;
    if (mprotect((void *)(uintptr_t)page, 0x4000, 0x3) != 0)
        return false;
    *(volatile uint64_t *)(uintptr_t)at = fn;
    mprotect((void *)(uintptr_t)page, 0x4000, 0x1);
    return true;
}
static bool ex_rec_install(void)
{
    const uint64_t a = ex_got_read(EX_VA_PROHIBIT), b = ex_got_read(EX_VA_PERMIT);
    if (!a || !b)
        return false;
    g_ex_prohibit = (ex_share_fn)(uintptr_t)a, g_ex_permit = (ex_share_fn)(uintptr_t)b;
    return ex_got_write(EX_VA_PERMIT, (uint64_t)(uintptr_t)&ex_permit_hook) &&
           ex_got_write(EX_VA_PROHIBIT, (uint64_t)(uintptr_t)&ex_prohibit_hook);
}
/* the worker: the row changed (or this launch began with it ON) - what the game stopped before is given back, and put in
 * again at OFF. Before the game has started the library the calls fail: tried again every 5 s, for 5 minutes */
static void ex_rec_poll(int want, uint64_t now)
{
    static int done = 0, tries = 0;
    static uint64_t next = 0;
    if (!g_ex_prohibit || !g_ex_permit)
        return;
    if (want != __atomic_exchange_n(&g_ex_rec_on, want, __ATOMIC_ACQ_REL))
        tries = 0, next = 0;
    if (want == done || tries >= 60 || (next && now < next))
        return;
    uint32_t f = __atomic_load_n(&g_ex_rec.want, __ATOMIC_ACQUIRE), scene = 0;
    ex_maps maps = {};
    if (want && gb_has((uint32_t)EX_VA_RECMASK) && ex_rd(&maps, GAME_BASE + GB(EX_VA_RECMASK), &scene, 4))
        f |= scene;
    if (want)
        f |= EX_REC_KNOWN;
    int32_t bad = 0;
    uint32_t good = 0;
    for (uint32_t k = 0; k < 32u; k++)
        if (f >> k & 1u)
        {
            const int32_t rc = want ? g_ex_permit(1u << k) : g_ex_prohibit(1u << k);
            if (rc == 0)
                good |= 1u << k;
            else
                bad = rc;
        }
    tries++;
    next = now + NS_TO_TSC(5000000000ull);
    if (f == good || tries == 60 || tries == 1)
        flog(EX_LOG, "extras: record everywhere %s: features %#x %s, the system took %#x%s (rc %#x, try %d)\n",
             want ? "ON" : "OFF", f, want ? "given back" : "stopped again", good, f == good ? "" : " - again in 5 s",
             (unsigned)bad, tries);
    if (f == good || (good && tries >= 3)) /* a bit the system never knows does not hold up the rest */
        done = want;
}

/* ---- the water shaders (the housekeeping thread) ---- */
#define EX_WS_SLICE (4ull << 20) /* bytes looked at in one go */
#define EX_WS_MAXSITES 16
static volatile int g_ex_ws_want = 0;           /* the row (the worker) */
static volatile int g_ex_ws_state = EX_W_OFF;   /* what the page says */
struct ex_ws_run
{
    struct
    {
        int k;
        uint64_t a;
    } site[EX_WS_MAXSITES];
    int n;
    uint32_t seen;    /* bit k: shader k found */
    int range;        /* the EX_WS_RANGE being walked, */
    uint64_t at;      /* ... from here; 0: a new pass */
    int narrow, wide; /* whole passes done */
    uint64_t next, t0, bytes, busy_ns;
    uint32_t gone;    /* pages that went away under this pass */
    ex_ws_tail tail;
    ex_pipe pipe;     /* 0 / 0: not opened yet; -1: none here */
    bool written, said_none, said_refused;
};
static ex_ws_run g_ex_ws;
/* a copy of the game's memory for the search: through the pipe; without one, read at once after asking for that page */
static bool ex_ws_copy(const ex_ws_run *R, void *dst, uint64_t a, uint32_t n)
{
    if (R->pipe.wr > 0)
        return ex_pipe_copy(R->pipe, a, dst, n);
    ex_maps maps = {};
    return ex_rd(&maps, a, dst, n);
}
static void ex_ws_open(ex_ws_run *R)
{
    int fd[2] = {-1, -1};
    const alloc_shared *const sh = g_menu_ash; /* never imported: one missing import would stop the whole module */
    const int rc = sh && sh->fn_pipe ? ((int (*)(int *))(uintptr_t)sh->fn_pipe)(fd) : -1;
    const bool ok = rc == 0 && fd[0] > 0 && fd[1] > 0 && fcntl(fd[0], F_SETFL, O_NONBLOCK) == 0 &&
                    fcntl(fd[1], F_SETFL, O_NONBLOCK) == 0;
    if (!ok && rc == 0)
        close(fd[0]), close(fd[1]);
    R->pipe = ok ? ex_pipe{fd[0], fd[1]} : ex_pipe{-1, -1};
    flog(EX_LOG, "extras: water sun fix: %s\n",
         ok ? "looking for the four water shaders (through a pipe)"
            : "looking for the four water shaders (no pipe here: the shader memory only)");
}
static bool ex_ws_put(ex_maps *m, uint64_t a, uint32_t w)
{
    const uint32_t prot = ex_prot(m, a, 4);
    if (!(prot & 1u))
        return false;
    const uint64_t page = a & ~0x3fffull;
    const bool lift = !(prot & 2u);
    if (lift && mprotect((void *)(uintptr_t)page, 0x4000, (int)(prot | 2u)) != 0) /* the GPU's bits with it */
        return false;
    __atomic_store_n((uint32_t *)(uintptr_t)a, w, __ATOMIC_SEQ_CST);
    ps5vk_flush_cpu_cache((const void *)(uintptr_t)a, 4);
    if (lift)
        (void)mprotect((void *)(uintptr_t)page, 0x4000, (int)prot);
    return *(volatile uint32_t *)(uintptr_t)a == w;
}
/* every site at the row's side; -1: one is neither (the game loaded something else there), 0: not writable, 1: done */
static int ex_ws_set(ex_ws_run *R, bool on)
{
    ex_maps maps = {};
    for (int i = 0; i < R->n; i++)
    {
        uint8_t b[8];
        const uint64_t a = R->site[i].a;
        const int st = ex_ws_copy(R, b, a, 8) ? ex_ws_state(R->site[i].k, b) : -1;
        if (st < 0)
            return -1;
        if (st != (on ? 1 : 0) &&
            !ex_ws_write(R->site[i].k, on, [&](uint32_t off, uint32_t w) { return ex_ws_put(&maps, a + off, w); }))
            return 0;
    }
    return 1;
}
/* one slice of the walk over the game's GPU memory; true at the end of a pass */
static __attribute__((noinline)) bool ex_ws_slice(ex_ws_run *R)
{
    const uint64_t hi = EX_WS_RANGE[R->range][1];
    if (!R->at)
        R->at = EX_WS_RANGE[R->range][0], R->t0 = tsc(), R->bytes = R->busy_ns = 0, R->gone = 0, R->tail.n = 0;
    const uint64_t t = tsc();
    uint64_t left = EX_WS_SLICE;
    alignas(16) uint8_t win[EX_WS_KEEP + EX_WS_PAGE]; /* the thread's stack has 128 KiB; the module has no room for more */
    for (int asks = 0; asks < 256 && left && R->at < hi; asks++)
    {
        void *s = nullptr, *e = nullptr;
        uint32_t prot = 0;
        if (sceKernelQueryMemoryProtection((void *)(uintptr_t)R->at, &s, &e, &prot) != 0 ||
            (uint64_t)(uintptr_t)e <= R->at)
        {
            R->at = (R->at & ~0xffffull) + 0x10000ull; /* a hole */
            continue;
        }
        const uint64_t end = (uint64_t)(uintptr_t)e < hi ? (uint64_t)(uintptr_t)e : hi;
        if (!(prot & 1u))
        {
            R->at = end;
            continue;
        }
        while (left && R->at + EX_WS_PAGE <= end)
        {
            const bool ok = ex_ws_page(
                &R->tail, win, R->at, EX_WS_PAGE, [&](void *dst, uint64_t a, uint32_t n) { return ex_ws_copy(R, dst, a, n); },
                [&](int k, uint64_t a) {
                    for (int i = 0; i < R->n; i++)
                        if (R->site[i].a == a)
                            return;
                    if (R->n < EX_WS_MAXSITES)
                    {
                        R->site[R->n].k = k, R->site[R->n].a = a, R->n++;
                        R->seen |= 1u << k;
                        flog(EX_LOG, "extras: water sun fix: shader %d at %#llx (memory %#llx..%#llx prot %#x)\n", k,
                             (unsigned long long)a, (unsigned long long)(uintptr_t)s, (unsigned long long)(uintptr_t)e, prot);
                    }
                });
            R->at += EX_WS_PAGE, left -= EX_WS_PAGE;
            R->bytes += ok ? EX_WS_PAGE : 0u;
            if (!ok)
            {
                R->gone++;
                break; /* asked again from the next page */
            }
        }
        if (R->at < end && R->at + EX_WS_PAGE > end)
            R->at = end; /* (mappings are whole pages: not expected) */
    }
    R->busy_ns += TSC_NS(t, tsc());
    return R->at >= hi;
}
static void ex_hk_tick(void)
{
    ex_ws_run *const R = &g_ex_ws;
    const bool on = __atomic_load_n(&g_ex_ws_want, __ATOMIC_ACQUIRE) != 0;
    if (!on && !R->written)
    {
        g_ex_ws_state = EX_W_OFF;
        return;
    }
    const uint64_t now = tsc();
    static bool was = false;
    if (on != was)
        was = on, R->next = 0;
    if (now < R->next || !sceKernelQueryMemoryProtection)
        return;
    if (!on) /* the game's own bytes back; the places are kept for the next ON */
    {
        const int rc = ex_ws_set(R, false);
        flog(EX_LOG, "extras: water sun fix OFF: %s\n", rc == 1 ? "the game's shaders as they were"
                                                       : rc < 0 ? "a shader is gone (nothing to put back)"
                                                                : "NOT put back: the memory could not be written");
        R->written = false;
        g_ex_ws_state = EX_W_OFF;
        if (rc < 0)
            R->n = 0, R->seen = 0;
        return;
    }
    if (R->seen == (1u << EX_WS_N) - 1u)
    {
        const int rc = ex_ws_set(R, true);
        R->next = now + NS_TO_TSC(15000000000ull);
        if (rc < 0) /* loaded again somewhere else */
        {
            flog(EX_LOG, "extras: water sun fix: a shader moved, looking again\n");
            R->n = 0, R->seen = 0, R->at = 0, R->range = 0, R->narrow = R->wide = 0, R->written = false;
            g_ex_ws_state = EX_W_SEARCH;
            return;
        }
        if (rc == 1 && !R->written)
            flog(EX_LOG, "extras: water sun fix ON: %d places in 4 shaders\n", R->n);
        if (rc == 0 && !R->said_refused)
            R->said_refused = true, flog(EX_LOG, "extras: water sun fix: the shaders cannot be written\n");
        R->written = R->written || rc == 1;
        g_ex_ws_state = rc == 1 ? EX_W_ON : EX_W_REFUSED;
        return;
    }
    if (g_ex_ws_state != EX_W_NONE)
        g_ex_ws_state = EX_W_SEARCH;
    if (!R->pipe.wr)
        ex_ws_open(R);
    if (!ex_ws_slice(R))
    {
        R->next = now + NS_TO_TSC(100000000ull);
        return;
    }
    (R->range ? R->wide : R->narrow)++;
    const bool all = R->seen == (1u << EX_WS_N) - 1u;
    if (all || R->range || R->narrow <= EX_WS_NARROW_TRIES)
        flog(EX_LOG, "extras: water sun fix: pass %d over %s: shaders found %#x, %llu MiB in %llu ms of reading, %llu s, "
                     "%u pages went away\n",
             R->narrow + R->wide, R->range ? "all the game's GPU memory" : "the shader memory", R->seen,
             (unsigned long long)(R->bytes >> 20), (unsigned long long)(R->busy_ns / 1000000ull),
             (unsigned long long)(TSC_NS(R->t0, tsc()) / 1000000000ull), R->gone);
    R->at = 0;
    if (all)
    {
        R->next = 0;
        return;
    }
    const bool one = R->pipe.wr < 0; /* without the pipe only the shader memory is read */
    if (R->range ? R->wide >= EX_WS_WIDE_TRIES : one && R->narrow >= 3 * EX_WS_NARROW_TRIES)
    {
        g_ex_ws_state = EX_W_NONE;
        if (!R->said_none)
            R->said_none = true, flog(EX_LOG, "extras: water sun fix: not the shaders this fix knows - nothing changed\n");
    }
    /* the shaders come in with the world: the narrow range again and again, all of it after every third pass until the
     * row has said they are not there */
    R->range = !one && !R->range && R->wide < EX_WS_WIDE_TRIES && R->narrow % EX_WS_NARROW_TRIES == 0 ? 1 : 0;
    R->next = now + NS_TO_TSC(g_ex_ws_state == EX_W_NONE ? 60000000000ull : 20000000000ull);
}

/* ---- the page ---- */
/* menu_install, after the pad hook: the values from the switches, the recording hooks, the page's rows */
static void ex_load(void)
{
    const ex_vals v = ex_from_switches([](const char *n) { return flag_on(n); });
    static const uint64_t NEED[5] = {EX_VA_PLAYER, EX_VA_STRIDE, EX_VA_TABLE, EX_VA_POOLS, EX_VA_PAD0};
    bool all = sceKernelQueryMemoryProtection != nullptr && g_menu_hook_rc == 0;
    for (uint64_t va : NEED)
        all = all && gb_has((uint32_t)va);
    g_ex_steer_ok = all;
    const bool rec = ex_rec_install();
    __atomic_store_n(&g_ex_rec_on, v.rec, __ATOMIC_RELEASE);
    mpad_lock();
    g_ex = v;
    g_ex_ps = ex_page_state{EX_W_OFF, rec, all};
    md_build_ex_page(g_ex, g_ex_ps);
    mpad_unlock();
    __atomic_store_n(&g_ex_ws_want, v.water, __ATOMIC_RELEASE);
    flog(EX_LOG, "extras: smooth steering %d%s, water sun fix %s, record everywhere %s%s (R1 in the menu)\n", v.steer,
         all ? "" : " (NOT available: a place is not known here)", v.water ? "ON" : "OFF", v.rec ? "ON" : "OFF",
         rec ? "" : " (NOT available: the game's calls were not found)");
}
/* the menu opened: the switches as they are now, unless a press is on its way (menu_poll, under the pad lock) */
static void ex_on_open(void)
{
    if (__atomic_load_n(&g_ex_rev, __ATOMIC_ACQUIRE) != g_ex_rev_done)
        return;
    g_ex = ex_from_switches([](const char *n) { return flag_on(n); });
    md_build_ex_page(g_ex, g_ex_ps);
    __atomic_store_n(&g_ex_ws_want, g_ex.water, __ATOMIC_RELEASE);
}
/* a press on row s (menu_input, under the pad lock) */
static void ex_pad(int s, uint32_t pressed)
{
    const int d = (pressed & MB_RIGHT) ? 1 : (pressed & MB_LEFT) ? -1 : 0;
    if (!ex_press(g_ex, s, d, (pressed & MB_CROSS) != 0))
        return;
    md_build_ex_page(g_ex, g_ex_ps);
    __atomic_add_fetch(&g_ex_rev, 1u, __ATOMIC_RELEASE);
    g_menu_change++;
}
/* the worker, twice a second */
static void ex_poll(void)
{
    const uint64_t now = tsc();
    const uint32_t rev = __atomic_load_n(&g_ex_rev, __ATOMIC_ACQUIRE);
    mpad_lock();
    const ex_vals v = g_ex;
    const int w = g_ex_ws_state;
    if (w != g_ex_ps.water)
    {
        g_ex_ps.water = w;
        md_build_ex_page(g_ex, g_ex_ps);
        g_menu_change++;
    }
    const bool drive = g_ex_driving;
    const ex_dz z = g_ex_dz;
    const int32_t h = g_ex_pad0;
    mpad_unlock();
    if (rev != g_ex_rev_done)
    {
        g_ex_rev_done = rev;
        ex_to_switches(v, [](const char *n, bool on) { flag_set(n, on); });
        flog(EX_LOG, "extras: picked in the menu: smooth steering %d, water sun fix %s, record everywhere %s\n", v.steer,
             v.water ? "ON" : "OFF", v.rec ? "ON" : "OFF");
    }
    __atomic_store_n(&g_ex_ws_want, v.water, __ATOMIC_RELEASE);
    ex_rec_poll(v.rec, now);
    static uint32_t drives_said = 0, kept_said = 0;
    static bool drive_was = false;
    if (g_ex_drives != drives_said && drives_said < 5u) /* the first five times */
    {
        drives_said = g_ex_drives;
        flog(EX_LOG, "extras: in a vehicle (pad %#x, dead zone %d %% in / %d %% out): smooth steering %d\n", (unsigned)h,
             (int)(z.inner * 100.0f + 0.5f), (int)(z.outer * 100.0f + 0.5f), v.steer);
    }
    if (drive_was && !drive && drives_said <= 5u)
        flog(EX_LOG, "extras: out of the vehicle: %llu stick reads changed so far\n", (unsigned long long)g_ex_steered);
    drive_was = drive;
    const uint32_t kept = __atomic_load_n(&g_ex_rec_kept, __ATOMIC_ACQUIRE);
    if (kept != kept_said && kept_said < 8u)
    {
        kept_said = kept;
        flog(EX_LOG, "extras: record everywhere: the game asked to stop recording (%u so far, features now %#x): not done\n",
             kept, __atomic_load_n(&g_ex_rec.want, __ATOMIC_ACQUIRE));
    }
}
