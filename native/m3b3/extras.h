/* extras.h - the EXTRAS page (R1 from any page of the open menu): small features that change the game itself, each off
 * by default and live. Here the parts without console code: the page's rows, the steering curve, the in-vehicle check, the
 * water shaders' table and the rule for writing them, what the recording block does; extras.inc runs them on the
 * console, tests/extras_test.cpp checks every one of them.
 *
 *   Smooth steering     the left stick's left / right is finer around the centre while the player sits in a vehicle; full
 *                       lock stays full lock. The curve x * (a + (1 - a) * x^2), its share a = 0.40 and the in-vehicle
 *                       check are Diner0l's: GTA6-Car-Smooth-Control, MIT licence, (c) Diner0l. Theirs is a hook in the
 *                       game's pad update; ours changes the stick's bytes in the game's scePadReadState, which the menu
 *                       already goes through, so no game code is written.
 *   Water sun fix       the sun's path on water is dimmed by clouds, as on land: one instruction in each of the game's
 *                       four PS_ResolveDeferred shaders. The bug, the four signatures and the new instructions are
 *                       Diner0l's: GTA6-Water-Sun-Fix, GPL-3.0, (c) Diner0l. Found by exact bytes; a game version whose
 *                       shaders differ is left alone and the row says so.
 *   Record everywhere   the game asks the system to stop Share / Create in some scenes; ON, it does not. */
#pragma once
#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

/* ---- the values and their switches (/data/viceFx/ps5-fg-<name>) ---- */
enum
{
    EX_STEER_OFF,
    EX_STEER_LIGHT,
    EX_STEER_MEDIUM,
    EX_STEER_STRONG,
    EX_NSTEER
};
static const float EX_STEER_A[EX_NSTEER] = {1.0f, 0.65f, 0.40f, 0.25f}; /* the curve's linear share */
static const char *const EX_STEER_SW[EX_NSTEER] = {"", "steer-light", "steer-medium", "steer-strong"};
#define EX_WATER_SW "watersun"
#define EX_REC_SW "recordall"
struct ex_vals
{
    int steer; /* EX_STEER_* */
    int water; /* 0 / 1 */
    int rec;   /* 0 / 1 */
};
/* the switches -> the values. Several steering switches set by hand: the lightest of them */
template <class F> static inline ex_vals ex_from_switches(F on)
{
    ex_vals v = {EX_STEER_OFF, on(EX_WATER_SW) ? 1 : 0, on(EX_REC_SW) ? 1 : 0};
    for (int k = EX_NSTEER - 1; k > EX_STEER_OFF; k--)
        if (on(EX_STEER_SW[k]))
            v.steer = k;
    return v;
}
template <class F> static inline void ex_to_switches(const ex_vals &v, F set)
{
    for (int k = EX_STEER_OFF + 1; k < EX_NSTEER; k++)
        set(EX_STEER_SW[k], v.steer == k);
    set(EX_WATER_SW, v.water != 0);
    set(EX_REC_SW, v.rec != 0);
}

/* ---- smooth steering ---- */
/* the game's own dead zone (its pad update): out = v / |v| * clamp((|v| - inner) / (1 - inner - outer)) */
struct ex_dz
{
    float inner, outer;
};
#define EX_DZ_INNER_DEF 0.25f /* only when the game's own cannot be read */
#define EX_DZ_OUTER_DEF 0.10f
/* the four words of the game's pad: a negative override means the pad's own value. Anything not sane: the defaults */
static inline ex_dz ex_dz_from(float over_in, float own_in, float over_out, float own_out)
{
    ex_dz z = {over_in < 0.0f ? own_in : over_in, over_out < 0.0f ? own_out : over_out};
    if (!(z.inner >= 0.0f && z.inner <= 0.6f))
        z.inner = EX_DZ_INNER_DEF;
    if (!(z.outer >= 0.0f && z.outer <= 0.3f))
        z.outer = EX_DZ_OUTER_DEF;
    return z;
}
static inline float ex_sqrt(float x)
{
    return __builtin_sqrtf(x);
}
static inline float ex_axis(uint8_t b) /* as the game reads it */
{
    const float x = ((float)b - 127.5f) / 127.0f;
    return x < -1.0f ? -1.0f : x > 1.0f ? 1.0f : x;
}
static inline uint8_t ex_byte(float x)
{
    const float b = 127.5f + 127.0f * x;
    return b <= 0.0f ? 0 : b >= 255.0f ? 255 : (uint8_t)(b + 0.5f);
}
/* what the game makes of the two bytes: x and y after its dead zone */
static inline void ex_game_stick(uint8_t bx, uint8_t by, const ex_dz &z, float *ox, float *oy)
{
    const float x = ex_axis(bx), y = ex_axis(by), m = ex_sqrt(x * x + y * y);
    if (!(m > z.inner))
    {
        *ox = *oy = 0.0f;
        return;
    }
    float k = (m - z.inner) / (1.0f - z.inner - z.outer);
    k = k > 1.0f ? 1.0f : k;
    *ox = x / m * k, *oy = y / m * k;
}
/* the two bytes changed so that the game's own dead zone gives the curve's x and the same y. false: nothing to do */
static inline bool ex_steer(uint8_t *bx, uint8_t *by, float a, const ex_dz &z)
{
    float ox, oy;
    ex_game_stick(*bx, *by, z, &ox, &oy);
    const float ax = ox < 0.0f ? -ox : ox;
    if (a >= 1.0f || ax <= 0.0f || ax >= 0.995f) /* the centre and full lock stay as they are */
        return false;
    const float cx = ox * (a + (1.0f - a) * ox * ox);
    const float k = ex_sqrt(cx * cx + oy * oy);
    if (!(k > 0.0f))
        return false;
    const float m = z.inner + k * (1.0f - z.inner - z.outer);
    *bx = ex_byte(cx / k * m), *by = ex_byte(oy / k * m);
    return true;
}

/* the game's memory, through the caller: copy n bytes at a; false when it is not readable */
struct ex_mem
{
    void *ctx;
    bool (*read)(void *ctx, uint64_t a, void *dst, uint32_t n);
};
struct ex_veh_at /* where the four globals are (extras.inc: GAME_BASE + GB(EX_VA_*)) */
{
    uint64_t player, stride, table, pools;
};
template <class T> static inline bool ex_get(const ex_mem &m, uint64_t a, T *out)
{
    return a >= 0x10000ull && a < 0x0000800000000000ull && m.read(m.ctx, a, out, (uint32_t)sizeof(T));
}
/* is the player in a vehicle? As the game's GET_VEHICLE_PED_IS_IN (Diner0l, above): the ped's component 0x47 holds the
 * vehicle while bit 5 (or bit 11: getting in / out) of its flags is set. Anything unreadable or unexpected: no */
static inline bool ex_in_vehicle(const ex_mem &m, const ex_veh_at &g)
{
    uint64_t ped = 0, table = 0, pools = 0, size = 0, base = 0, veh = 0;
    uint32_t h = 0, stride = 0, fl = 0;
    uint16_t c = 0xffffu;
    uint8_t type = 0;
    if (!ex_get(m, g.player, &ped) || !ex_get(m, ped + 0x9cu, &h) || (h & 0x3e0000u) != 0x60000u)
        return false;
    if (!ex_get(m, g.stride, &stride) || !ex_get(m, g.table, &table) || !ex_get(m, g.pools, &pools) || !table ||
        stride <= 0x47u || stride > 0x1000u)
        return false;
    if (!ex_get(m, table + 2ull * ((uint64_t)(h & 0x1ffffu) * stride + 0x47u), &c) || c == 0xffffu)
        return false;
    if (!ex_get(m, pools + 0x470u, &base) || !ex_get(m, pools + 0x478u, &size) || !base || !size || size > 0x100000u)
        return false;
    const uint64_t comp = base + c * size;
    if (!ex_get(m, comp + 0x10u, &fl) || !(fl & (1u << 5 | 1u << 11)))
        return false;
    return ex_get(m, comp + ((fl & (1u << 5)) ? 0x8a8u : 0x8f8u), &veh) && veh && ex_get(m, veh + 0x30u, &type) &&
           (type & 0xfeu) == 2u;
}

/* ---- water sun fix ---- */
#define EX_WS_N 4
struct ex_ws_def
{
    uint8_t before[16], orig[8], neu[8], after[8]; /* the 16 bytes before the site, the site, what goes there, after */
};
static const ex_ws_def EX_WS[EX_WS_N] = {
    {{0x6a, 0x06, 0x86, 0x86, 0x03, 0x00, 0x41, 0xd5, 0x12, 0x07, 0xae, 0x01, 0x24, 0x04, 0xea, 0xbe},
     {0xf9, 0x00, 0x39, 0x7c, 0x03, 0x00, 0x06, 0x86},
     {0x11, 0x25, 0x22, 0x10, 0x80, 0x06, 0x32, 0x7c},
     {0x1e, 0x00, 0x88, 0xbf, 0x3f, 0x07, 0x08, 0x06}},
    {{0x6a, 0x06, 0x86, 0x86, 0x00, 0x00, 0x41, 0xd5, 0x21, 0x01, 0xae, 0x01, 0x0c, 0x04, 0xea, 0xbe},
     {0xf9, 0x00, 0x39, 0x7c, 0x00, 0x00, 0x06, 0x86},
     {0x20, 0x43, 0x40, 0x10, 0x80, 0x00, 0x32, 0x7c},
     {0x1e, 0x00, 0x88, 0xbf, 0x23, 0x01, 0x02, 0x06}},
    {{0x6a, 0x06, 0x86, 0x86, 0x05, 0x00, 0x41, 0xd5, 0x0f, 0x0b, 0xae, 0x01, 0x32, 0x04, 0xea, 0xbe},
     {0xf9, 0x00, 0x39, 0x7c, 0x05, 0x00, 0x06, 0x86},
     {0x0e, 0x1f, 0x1c, 0x10, 0x80, 0x0a, 0x32, 0x7c},
     {0x1e, 0x00, 0x88, 0xbf, 0x0d, 0x0b, 0x0c, 0x06}},
    {{0x6a, 0x06, 0x86, 0x86, 0x00, 0x00, 0x41, 0xd5, 0x11, 0x01, 0xae, 0x01, 0x06, 0x04, 0xea, 0xbe},
     {0xf9, 0x00, 0x39, 0x7c, 0x00, 0x00, 0x06, 0x86},
     {0x10, 0x23, 0x20, 0x10, 0x80, 0x00, 0x32, 0x7c},
     {0x1e, 0x00, 0x88, 0xbf, 0x20, 0x01, 0x02, 0x06}},
};
#define EX_WS_SIG 32u /* before + site + after */
#define EX_WS_SITE 16u
/* a site's eight bytes: 0 the game's, 1 ours, -1 anything else (left alone) */
static inline int ex_ws_state(int k, const uint8_t *b)
{
    return !memcmp(b, EX_WS[k].orig, 8) ? 0 : !memcmp(b, EX_WS[k].neu, 8) ? 1 : -1;
}
/* the shader whose 32 bytes are at p, or -1 */
static inline int ex_ws_match(const uint8_t *p)
{
    for (int k = 0; k < EX_WS_N; k++)
        if (!memcmp(p, EX_WS[k].before, 16) && !memcmp(p + 24, EX_WS[k].after, 8) && ex_ws_state(k, p + 16) >= 0)
            return k;
    return -1;
}
/* every match in [p, p + n): found(k, offset of the site) */
template <class F> static inline void ex_ws_scan(const uint8_t *p, uint64_t n, F found)
{
    static const uint32_t HEAD = 0x8686066au; /* the four signatures' first word */
    for (uint64_t i = 0; i + EX_WS_SIG <= n; i += 4)
    {
        uint32_t w;
        memcpy(&w, p + i, 4);
        if (w != HEAD)
            continue;
        const int k = ex_ws_match(p + i);
        if (k >= 0)
            found(k, i + EX_WS_SITE);
    }
}
/* The game may give memory back while it is being read, and a plain read of it would end the game. So a page is copied
 * through a pipe: write() makes the kernel read it, and answers EFAULT for memory that is not there. Both ends must not
 * block (extras.inc), the pipe is empty before and after. false: nothing usable in dst */
struct ex_pipe
{
    int rd, wr;
};
static inline bool ex_pipe_copy(const ex_pipe &p, uint64_t a, void *dst, uint32_t n)
{
    uint32_t done = 0;
    bool ok = true;
    while (ok && done < n)
    {
        const ssize_t w = write(p.wr, (const void *)(uintptr_t)(a + done), n - done);
        if (w < 0 && errno == EINTR)
            continue;
        ok = w > 0;
        for (ssize_t got = 0; ok && got < w;)
        {
            const ssize_t r = read(p.rd, (uint8_t *)dst + done + got, (size_t)(w - got));
            if (r < 0 && errno == EINTR)
                continue;
            ok = r > 0;
            got += ok ? r : 0;
        }
        done += ok ? (uint32_t)w : 0u;
    }
    if (!ok)
    {
        uint8_t left[256]; /* what went in before the bad byte */
        while (read(p.rd, left, sizeof(left)) > 0)
            ;
    }
    return ok;
}
/* the walk, a page at a time: the last 28 bytes of a page are kept, for a signature that goes on in the next one */
#define EX_WS_PAGE 0x4000u
#define EX_WS_KEEP (EX_WS_SIG - 4u)
struct ex_ws_tail
{
    uint8_t b[EX_WS_KEEP];
    uint32_t n;    /* bytes kept, */
    uint64_t next; /* ... that end at this address */
};
/* the page at a, n bytes (EX_WS_KEEP..EX_WS_PAGE, a multiple of 4), through win (EX_WS_KEEP + EX_WS_PAGE bytes):
 * copy(dst, a, n) brings it, found(k, address of the site). false: it could not be copied */
template <class C, class F>
static inline bool ex_ws_page(ex_ws_tail *t, uint8_t *win, uint64_t a, uint32_t n, C copy, F found)
{
    const uint32_t c = t->next == a ? t->n : 0u;
    t->n = 0;
    if (!copy(win + EX_WS_KEEP, a, n))
        return false;
    memcpy(win + EX_WS_KEEP - c, t->b, c);
    ex_ws_scan(win + EX_WS_KEEP - c, c + n, [&](int k, uint64_t off) { found(k, a - c + off); });
    memcpy(t->b, win + n, EX_WS_KEEP);
    t->n = EX_WS_KEEP, t->next = a + n;
    return true;
}
/* the two words of a site, in the order that never leaves a mix that loses the saved exec mask (Diner0l): ON the second
 * word first, OFF the first word first. put(offset, word) stores one word; true when all of it went */
template <class F> static inline bool ex_ws_write(int k, bool on, F put)
{
    const uint8_t *const b = on ? EX_WS[k].neu : EX_WS[k].orig;
    uint32_t w0, w1;
    memcpy(&w0, b, 4), memcpy(&w1, b + 4, 4);
    return on ? put(4u, w1) && put(0u, w0) : put(0u, w0) && put(4u, w1);
}
/* where the game keeps its shaders on the GPU's side: the narrow range first, then all of it (Diner0l) */
static const uint64_t EX_WS_RANGE[2][2] = {{0x1068000000ull, 0x1076000000ull}, {0x1060000000ull, 0x10f4c00000ull}};
#define EX_WS_NARROW_TRIES 3 /* whole passes over the narrow range before the wide one */
#define EX_WS_WIDE_TRIES 2   /* then the row says the shaders are not in this game version */
enum
{
    EX_W_OFF,     /* the row is OFF (and nothing of ours is in the shaders) */
    EX_W_SEARCH,  /* looking for the four shaders */
    EX_W_ON,      /* all found and changed */
    EX_W_NONE,    /* not found: another game version, nothing changed */
    EX_W_REFUSED, /* found, but the memory could not be written */
    EX_W_COUNT
};

/* ---- record everywhere ---- */
/* the game's two calls, seen by our hooks: what it wants stopped now (its features' bits) */
struct ex_rec
{
    uint32_t want; /* the features the game has asked to stop and not given back */
};
static inline bool ex_rec_prohibit(ex_rec *r, uint32_t f, int on) /* true: hand the call to the system */
{
    __atomic_or_fetch(&r->want, f, __ATOMIC_ACQ_REL);
    return !on;
}
static inline void ex_rec_permit(ex_rec *r, uint32_t f)
{
    __atomic_and_fetch(&r->want, ~f, __ATOMIC_ACQ_REL);
}
/* the features the game's code names itself (0x1 at the start, 0x10 its own switch), given back when the row goes ON
 * besides what our hooks saw: they came in after the game's first calls */
#define EX_REC_KNOWN 0x11u

/* ---- the page's rows ---- */
enum
{
    EX_R_STEER,
    EX_R_WATER,
    EX_R_REC,
    EX_NROWS
};
struct ex_page_state
{
    int water;     /* EX_W_* */
    bool rec_ok;   /* the two calls were found and hooked */
    bool steer_ok; /* the pad goes through us and the game's words have a place in this build */
};
static const char *const EX_H_STEER[EX_NSTEER] = {
    "OFF: the game's own steering. LIGHT to STRONG: finer\nsteering around the centre while you drive.",
    "In a vehicle: a little finer around the centre.\nFull lock stays full lock. At once.",
    "In a vehicle: finer around the centre.\nFull lock stays full lock. At once.",
    "In a vehicle: the finest around the centre.\nFull lock stays full lock. At once."};
static const char *const EX_H_STEER_NO = "Not available: the game's pad could not be reached.\nNothing is changed.";
static const char *const EX_H_WATER[EX_W_COUNT] = {
    "The sun's glare on water behind clouds: the game\nforgets to dim it. ON dims it, as on land.",
    "Looking for the game's water shaders.\nThis takes up to a few minutes after the start.",
    "On: clouds dim the sun's glare on water, as on land.\nUnder a clear sky nothing changes.",
    "The water shaders are not the ones this fix knows:\nnothing is changed in this game version.",
    "The water shaders are there but cannot be written.\nNothing is changed."};
static const char *const EX_H_REC[2] = {
    "The game stops Share / Create in some scenes.\nON: it cannot. At once.",
    "Share / Create works in every scene.\nOFF: the game's own rule again. At once."};
static const char *const EX_H_REC_NO = "Not available: the game's two calls were not found.\nNothing is changed.";
#if defined(MD_MAX_ITEMS)
static md_item g_ex_items[EX_NROWS];
static_assert(EX_NROWS <= MD_MAX_ITEMS, "the EXTRAS page's rows fit a page");
static inline void md_build_ex_page(const ex_vals &v, const ex_page_state &s)
{
    const int st = v.steer >= 0 && v.steer < EX_NSTEER ? v.steer : 0;
    g_ex_items[EX_R_STEER] = md_item{"◉", "Smooth steering", EX_NSTEER, {"OFF", "LIGHT", "MEDIUM", "STRONG"},
                                     s.steer_ok ? EX_H_STEER[st] : EX_H_STEER_NO};
    g_ex_items[EX_R_STEER].greyed = !s.steer_ok;
    const int w = !v.water ? EX_W_OFF : s.water > EX_W_OFF && s.water < EX_W_COUNT ? s.water : EX_W_SEARCH;
    g_ex_items[EX_R_WATER] = md_item{"☀", "Water sun fix", 2, {"OFF", "ON"}, EX_H_WATER[w]};
    g_ex_items[EX_R_REC] = md_item{"▦", "Record everywhere", 2, {"OFF", "ON"},
                                   s.rec_ok ? EX_H_REC[v.rec ? 1 : 0] : EX_H_REC_NO};
    g_ex_items[EX_R_REC].greyed = !s.rec_ok;
}
static inline int ex_row_val(const ex_vals &v, int row)
{
    return row == EX_R_STEER ? (v.steer >= 0 && v.steer < EX_NSTEER ? v.steer : 0)
           : row == EX_R_WATER ? (v.water ? 1 : 0)
           : row == EX_R_REC   ? (v.rec ? 1 : 0)
                               : 0;
}
/* a press (d: -1 left, +1 right, 0; cross): true when a value changed. Steering steps, held at both ends, Cross the next
 * one round; the two switches turn on any press */
static inline bool ex_press(ex_vals &v, int row, int d, bool cross)
{
    if (row < 0 || row >= EX_NROWS || g_ex_items[row].greyed || (!d && !cross))
        return false;
    if (row == EX_R_STEER)
    {
        const int cur = ex_row_val(v, row), to = d ? cur + d : (cur + 1) % EX_NSTEER;
        if (to < 0 || to >= EX_NSTEER)
            return false;
        v.steer = to;
    }
    else if (row == EX_R_WATER)
        v.water = !v.water;
    else
        v.rec = !v.rec;
    return true;
}
/* where Circle on EXTRAS goes. Never into the Trainer's or WINDYLIGHTING's pages: those keep a way back of their own,
 * and two that name each other would go round for ever */
struct ex_back
{
    int page, row;
};
static inline ex_back ex_back_from(int page, int row, bool own_way_back)
{
    return own_way_back || page < 0 || page >= MD_PAGES || page == MD_EX ? ex_back{0, 0} : ex_back{page, row};
}
#endif
