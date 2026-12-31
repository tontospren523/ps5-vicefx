/* Host test of extras.h (the EXTRAS page): see run_extras_test.sh.
 *   - the steering curve: over every pair of stick bytes and several dead zones, what the game makes of the changed bytes
 *     is the curve's value within the byte's own step; the centre and full lock untouched, left = right, never past the
 *     stock value, y kept; the dead zone's words, sane or not;
 *   - the in-vehicle check against a made-up game memory: in a car, getting in, on foot, each pointer missing, each value
 *     out of range, an entity of another type;
 *   - the water fix: the four signatures are Diner0l's (as his hex strings), found at every alignment of 4, across the
 *     steps of a long range, original or already changed, not when one byte differs; the order of the two words and what
 *     a failed first word leaves;
 *   - the recording block's bookkeeping; the page: rows, texts that fit, presses, switches both ways, the way back;
 *   - native/one/settings.inc lists every switch (argv[1]). */
#include "../menu_draw.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <map>
#include <set>
#include <string>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

static int g_fail = 0;
static long g_checks = 0;
#define CHECK(c, ...)                                                                                                  \
    do                                                                                                                 \
    {                                                                                                                  \
        g_checks++;                                                                                                    \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            if (g_fail++ < 40)                                                                                         \
                printf("FAIL (line %d): ", __LINE__), printf(__VA_ARGS__), printf("\n");                               \
        }                                                                                                              \
    } while (0)

static void steering()
{
    const ex_dz Z[] = {{0.25f, 0.10f}, {0.0f, 0.0f}, {0.15f, 0.05f}, {0.4f, 0.02f}};
    for (const ex_dz &z : Z)
        for (int s = 1; s < EX_NSTEER; s++)
        {
            const float a = EX_STEER_A[s], step = 1.0f / 127.0f / (1.0f - z.inner - z.outer);
            for (int by = 0; by < 256; by++)
            {
                float last = -2.0f;
                for (int bx = 0; bx < 256; bx++)
                {
                    uint8_t x = (uint8_t)bx, y = (uint8_t)by;
                    float ox, oy, nx, ny;
                    ex_game_stick(x, y, z, &ox, &oy);
                    const bool did = ex_steer(&x, &y, a, z);
                    ex_game_stick(x, y, z, &nx, &ny);
                    if (!did)
                        CHECK(x == bx && y == by, "untouched bytes changed");
                    const float want = std::fabs(ox) >= 0.995f ? ox : ox * (a + (1.0f - a) * ox * ox);
                    CHECK(std::fabs(nx - want) <= 1.3f * step && std::fabs(ny - oy) <= 1.3f * step,
                          "a %.2f dz %.2f/%.2f bytes %d,%d: %.4f,%.4f -> %.4f,%.4f want %.4f", (double)a, (double)z.inner,
                          (double)z.outer, bx, by, (double)ox, (double)oy, (double)nx, (double)ny, (double)want);
                    CHECK(std::fabs(nx) <= std::fabs(ox) + 1.3f * step && nx * ox >= 0.0f, "past stock or the other way");
                    if (by == 127 || by == 128)
                    {
                        /* the y byte's own rounding moves x back by at most 0.038 of a step (measured): 0.05 allowed */
                        CHECK(nx >= last - 0.05f * step, "not rising at %d", bx);
                        last = nx;
                        uint8_t mx = (uint8_t)(255 - bx), my = (uint8_t)(255 - by); /* left = right */
                        float qx, qy;
                        (void)ex_steer(&mx, &my, a, z);
                        ex_game_stick(mx, my, z, &qx, &qy);
                        CHECK(std::fabs(qx + nx) <= 1.01f * step, "left %.4f, right %.4f", (double)qx, (double)nx);
                    }
                }
            }
            uint8_t l = 0, r = 255, y = 128, y2 = 127, c = 128, cy = 127;
            CHECK(!ex_steer(&l, &y, a, z) && l == 0 && !ex_steer(&r, &y2, a, z) && r == 255, "full lock changed");
            if (z.inner > 0.0f)
                CHECK(!ex_steer(&c, &cy, a, z) && c == 128 && cy == 127, "the centre changed");
        }
    uint8_t x = 180, y = 128;
    CHECK(!ex_steer(&x, &y, EX_STEER_A[0], Z[0]) && x == 180, "OFF changes nothing");
    ex_dz d = ex_dz_from(-1.0f, 0.2f, -1.0f, 0.08f);
    CHECK(d.inner == 0.2f && d.outer == 0.08f, "the pad's own");
    d = ex_dz_from(0.3f, 0.2f, 0.0f, 0.08f);
    CHECK(d.inner == 0.3f && d.outer == 0.0f, "the overrides");
    d = ex_dz_from(-1.0f, -1.0f, -1.0f, 5.0f);
    CHECK(d.inner == EX_DZ_INNER_DEF && d.outer == EX_DZ_OUTER_DEF, "not sane: the defaults");
    d = ex_dz_from(NAN, 0.2f, 0.9f, 0.1f);
    CHECK(d.inner == EX_DZ_INNER_DEF && d.outer == EX_DZ_OUTER_DEF, "NaN, too large: the defaults");
}

struct fake
{
    std::map<uint64_t, uint8_t> b;
    std::set<uint64_t> gone;
    template <class T> void put(uint64_t a, T v)
    {
        uint8_t t[sizeof(T)];
        memcpy(t, &v, sizeof(T));
        for (size_t i = 0; i < sizeof(T); i++)
            b[a + i] = t[i];
    }
    static bool read(void *c, uint64_t a, void *dst, uint32_t n)
    {
        fake *const f = (fake *)c;
        if (f->gone.count(a))
            return false;
        for (uint32_t i = 0; i < n; i++)
        {
            const auto it = f->b.find(a + i);
            if (it == f->b.end())
                return false;
            ((uint8_t *)dst)[i] = it->second;
        }
        return true;
    }
};
static const ex_veh_at AT = {0x11000, 0x12000, 0x12010, 0x12020};
static fake world(uint32_t flags, uint8_t type)
{
    fake f;
    const uint64_t ped = 0x5000000, table = 0x6000000, pools = 0x7000000, base = 0x8000000, car = 0x9000000;
    const uint32_t id = 0x60000u | 0x123u, stride = 0x60u;
    f.put(AT.player, ped), f.put(ped + 0x9c, id | 0xff000000u);
    f.put(AT.stride, stride), f.put(AT.table, table), f.put(AT.pools, pools);
    f.put<uint16_t>(table + 2ull * (0x123u * stride + 0x47u), 7);
    f.put(pools + 0x470, base), f.put(pools + 0x478, (uint64_t)0xa00);
    const uint64_t comp = base + 7 * 0xa00;
    f.put(comp + 0x10, flags), f.put(comp + 0x8a8, car), f.put(comp + 0x8f8, car + 0x1000);
    f.put(car + 0x30, type), f.put(car + 0x1030, type);
    return f;
}
static void vehicle()
{
    auto in = [](fake f) { return ex_in_vehicle({&f, fake::read}, AT); };
    CHECK(in(world(0x20, 3)) && in(world(0x20, 2)), "in a vehicle");
    CHECK(in(world(0x800, 3)) && in(world(0x820, 3)), "getting in / out");
    CHECK(!in(world(0, 3)) && !in(world(0x7df, 3)), "on foot");
    CHECK(!in(world(0x20, 4)) && !in(world(0x20, 0)) && !in(world(0x800, 1)), "another kind of entity");
    fake f = world(0x20, 3);
    std::vector<uint64_t> asked;
    struct rec
    {
        fake *f;
        std::vector<uint64_t> *v;
    } r = {&f, &asked};
    CHECK(ex_in_vehicle({&r, [](void *c, uint64_t a, void *d, uint32_t n) {
                             ((rec *)c)->v->push_back(a);
                             return fake::read(((rec *)c)->f, a, d, n);
                         }},
                        AT) &&
              asked.size() == 11,
          "eleven reads, %zu", asked.size());
    for (uint64_t a : asked) /* each of them missing: no, and no crash */
    {
        fake g = world(0x20, 3);
        g.gone.insert(a);
        CHECK(!in(g), "%#llx not readable", (unsigned long long)a);
    }
    for (uint64_t a : {AT.player, AT.table, AT.pools, (uint64_t)0x7000470, (uint64_t)0x7000478})
    {
        fake g = world(0x20, 3);
        g.put(a, (uint64_t)0);
        CHECK(!in(g), "%#llx zero", (unsigned long long)a);
    }
    fake g = world(0x20, 3);
    g.put(0x500009cull, 0x20123u);
    CHECK(!in(g), "not a ped's number");
    g = world(0x20, 3), g.put(AT.stride, 0x47u);
    CHECK(!in(g), "fewer slots than the one asked for");
    g = world(0x20, 3), g.put<uint16_t>(0x6000000ull + 2ull * (0x123u * 0x60u + 0x47u), 0xffff);
    CHECK(!in(g), "no such component");
}

static std::vector<uint8_t> hex(const char *s)
{
    std::vector<uint8_t> v;
    for (; s[0]; s += 2)
        v.push_back((uint8_t)strtoul(std::string(s, 2).c_str(), nullptr, 16));
    return v;
}
static void water()
{
    static const char *const D[4][3] = { /* GTA6-Water-Sun-Fix's own table: signature, original, patch */
        {"6a068686030041d51207ae012404eabef900397c030006861e0088bf3f070806", "f900397c03000686", "112522108006327c"},
        {"6a068686000041d52101ae010c04eabef900397c000006861e0088bf23010206", "f900397c00000686", "204340108000327c"},
        {"6a068686050041d50f0bae013204eabef900397c050006861e0088bf0d0b0c06", "f900397c05000686", "0e1f1c10800a327c"},
        {"6a068686000041d51101ae010604eabef900397c000006861e0088bf20010206", "f900397c00000686", "102320108000327c"}};
    std::vector<std::vector<uint8_t>> sig;
    for (int k = 0; k < 4; k++)
    {
        const auto s = hex(D[k][0]), o = hex(D[k][1]), p = hex(D[k][2]);
        CHECK(s.size() == 32 && !memcmp(s.data(), EX_WS[k].before, 16) && !memcmp(&s[16], EX_WS[k].orig, 8) &&
                  !memcmp(&s[24], EX_WS[k].after, 8) && !memcmp(o.data(), EX_WS[k].orig, 8) &&
                  !memcmp(p.data(), EX_WS[k].neu, 8),
              "shader %d's bytes", k);
        CHECK(ex_ws_match(s.data()) == k && ex_ws_state(k, &s[16]) == 0 && ex_ws_state(k, p.data()) == 1, "shader %d", k);
        auto t = s;
        memcpy(&t[16], p.data(), 8);
        CHECK(ex_ws_match(t.data()) == k, "shader %d already changed", k);
        for (int i = 0; i < 32; i++)
        {
            auto u = s;
            u[(size_t)i] ^= 0x10;
            CHECK(ex_ws_match(u.data()) < 0, "shader %d byte %d differs", k, i);
        }
        auto h = s;
        memcpy(&h[16], p.data(), 4); /* half of the site */
        CHECK(ex_ws_match(h.data()) < 0 && ex_ws_state(k, &h[16]) == -1, "a mix is neither");
        sig.push_back(s);
    }
    /* pages walked one by one through a real pipe: a signature is found once, at its place, wherever the page's end cuts
     * it; a page that is gone (unmapped, or not readable) is told apart and costs neither the walk nor its neighbours */
    int fd[2];
    CHECK(pipe(fd) == 0 && fcntl(fd[0], F_SETFL, O_NONBLOCK) == 0 && fcntl(fd[1], F_SETFL, O_NONBLOCK) == 0, "a pipe");
    const ex_pipe pp = {fd[0], fd[1]};
    const uint32_t P = EX_WS_PAGE;
    uint8_t *const m = (uint8_t *)mmap(nullptr, 8 * P, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(m != MAP_FAILED, "memory");
    static uint8_t win[EX_WS_KEEP + EX_WS_PAGE];
    auto walk = [&](std::map<uint64_t, int> *got, std::set<int> *bad) {
        ex_ws_tail t = {};
        int twice = 0;
        for (int p = 0; p < 8; p++)
            if (!ex_ws_page(&t, win, (uint64_t)(uintptr_t)m + (uint64_t)p * P, P,
                            [&](void *d, uint64_t a, uint32_t n) { return ex_pipe_copy(pp, a, d, n); },
                            [&](int k, uint64_t a) { twice += !got->emplace(a - (uint64_t)(uintptr_t)m, k).second; }))
                bad->insert(p);
        return twice;
    };
    for (int shift = -36; shift <= 36; shift += 4) /* around the borders of pages 0|1, 1|2, 2|3, 6|7 */
    {
        memset(m, 0x6a, 8 * P);
        static const uint32_t AT[4] = {1, 2, 3, 7};
        std::map<uint64_t, int> want, got;
        std::set<int> bad;
        for (int k = 0; k < 4; k++)
        {
            const uint64_t at = (uint64_t)((int64_t)AT[k] * P + shift);
            memcpy(m + at, sig[(size_t)k].data(), 32), want[at + 16] = k;
        }
        CHECK(walk(&got, &bad) == 0 && got == want && bad.empty(), "shift %d: %zu found", shift, got.size());
    }
    memset(m, 0x6a, 8 * P);
    for (int p = 0; p < 8; p++)
        memcpy(m + (uint64_t)p * P + 64, sig[(size_t)p & 3].data(), 32);
    memcpy(m + 5 * P - 16, sig[0].data(), 32); /* goes on into a page that is gone */
    CHECK(munmap(m + 5 * P, P) == 0 && mprotect(m + 2 * P, P, PROT_NONE) == 0, "two pages gone");
    std::map<uint64_t, int> got;
    std::set<int> bad;
    CHECK(walk(&got, &bad) == 0 && bad == (std::set<int>{2, 5}) && got.size() == 6 && !got.count(2ull * P + 80) &&
              !got.count(5ull * P + 80) && got.count(3ull * P + 80) && got.count(6ull * P + 80),
          "pages gone: %zu found, %zu bad", got.size(), bad.size());
    uint8_t half[64];
    CHECK(!ex_pipe_copy(pp, (uint64_t)(uintptr_t)m + 5 * P - 32, half, 64) && read(fd[0], half, 1) < 0 &&
              ex_pipe_copy(pp, (uint64_t)(uintptr_t)m + 64, half, 32) && !memcmp(half, sig[0].data(), 32),
          "a copy cut by the end leaves the pipe empty");
    ex_ws_tail none = {};
    CHECK(ex_ws_page(&none, win, 0, P, [](void *, uint64_t, uint32_t) { return false; }, [](int, uint64_t) {}) == false,
          "a copy refused");
    munmap(m, 8 * P), close(fd[0]), close(fd[1]);
    for (int k = 0; k < 4; k++)
        for (int on = 0; on < 2; on++)
        {
            uint8_t b[8];
            memcpy(b, on ? EX_WS[k].orig : EX_WS[k].neu, 8);
            std::vector<uint32_t> order;
            CHECK(ex_ws_write(k, on != 0, [&](uint32_t off, uint32_t w) {
                      order.push_back(off);
                      memcpy(b + off, &w, 4);
                      return true;
                  }) && ex_ws_state(k, b) == on && order.size() == 2 && order[0] == (on ? 4u : 0u),
                  "shader %d %s: the order", k, on ? "ON" : "OFF");
            int n = 0;
            CHECK(!ex_ws_write(k, on != 0, [&](uint32_t, uint32_t) { return n++ != 0; }) && n == 1, "stops at the first");
        }
    CHECK(EX_WS_RANGE[1][0] < EX_WS_RANGE[0][0] && EX_WS_RANGE[0][1] < EX_WS_RANGE[1][1], "the wide range holds the narrow");
}

static void recording()
{
    ex_rec r = {0};
    CHECK(ex_rec_prohibit(&r, 1, 0) && r.want == 1, "OFF: the system gets it");
    CHECK(!ex_rec_prohibit(&r, 0x10, 1) && r.want == 0x11, "ON: it does not, and it is kept");
    ex_rec_permit(&r, 1);
    CHECK(r.want == 0x10, "given back by the game");
    ex_rec_permit(&r, 0x30);
    CHECK(r.want == 0, "more than was stopped");
}

static int lines_ok(const char *h)
{
    int n = 1;
    std::string s(h);
    size_t at = 0;
    for (;;)
    {
        const size_t e = s.find('\n', at);
        const std::string l = s.substr(at, e == std::string::npos ? e : e - at);
        if (l.empty() || md_text_w(MF_HELP, l.c_str(), 0.f) > (float)(MD_W - 2 * MD_L))
            return 0;
        if (e == std::string::npos)
            return n <= 2;
        at = e + 1, n++;
    }
}
static void page(const char *settings)
{
    for (int st = 0; st < 2; st++)
        for (int rec = 0; rec < 2; rec++)
            for (int w = -1; w <= EX_W_COUNT; w++)
                for (int v = 0; v < EX_NSTEER * 4; v++)
                {
                    const ex_vals x = {v / 4, v & 1, v >> 1 & 1};
                    md_build_ex_page(x, {w, rec != 0, st != 0});
                    int n = 0;
                    const md_item *const it = md_page_items(MD_EX, &n);
                    CHECK(it == g_ex_items && n == EX_NROWS, "the page has %d rows", n);
                    for (int r = 0; r < n; r++)
                    {
                        CHECK(it[r].help && lines_ok(it[r].help), "row %d's help is too long: %s", r, it[r].help);
                        const int k = ex_row_val(x, r);
                        CHECK(k >= 0 && k < it[r].nvals && it[r].vals[k], "row %d's value %d", r, k);
                        CHECK(md_text_w(MF_ROW, it[r].label, 0.f) < 520.f, "row %d's label", r);
                    }
                    CHECK(it[EX_R_STEER].greyed == !st && it[EX_R_REC].greyed == !rec && !it[EX_R_WATER].greyed, "greyed");
                }
    /* presses */
    md_build_ex_page({0, 0, 0}, {EX_W_OFF, true, true});
    ex_vals v = {0, 0, 0};
    CHECK(!ex_press(v, EX_R_STEER, -1, false) && v.steer == 0, "held at OFF");
    for (int k = 1; k < EX_NSTEER; k++)
        CHECK(ex_press(v, EX_R_STEER, 1, false) && v.steer == k, "right");
    CHECK(!ex_press(v, EX_R_STEER, 1, false) && v.steer == EX_STEER_STRONG, "held at STRONG");
    CHECK(ex_press(v, EX_R_STEER, 0, true) && v.steer == 0, "Cross goes round");
    CHECK(ex_press(v, EX_R_WATER, 0, true) && v.water == 1 && ex_press(v, EX_R_WATER, -1, false) && v.water == 0, "water");
    CHECK(ex_press(v, EX_R_REC, 1, false) && v.rec == 1 && ex_press(v, EX_R_REC, 0, true) && v.rec == 0, "recording");
    CHECK(!ex_press(v, EX_R_REC, 0, false) && !ex_press(v, -1, 1, false) && !ex_press(v, EX_NROWS, 1, true), "nothing");
    md_build_ex_page(v, {EX_W_OFF, false, false});
    CHECK(!ex_press(v, EX_R_STEER, 1, true) && !ex_press(v, EX_R_REC, 1, true) && ex_press(v, EX_R_WATER, 1, true),
          "greyed rows do nothing");
    /* the switches, both ways */
    std::set<std::string> sw;
    auto on = [&](const char *n) { return sw.count(n) != 0; };
    for (int k = 0; k < EX_NSTEER * 4; k++)
    {
        const ex_vals x = {k / 4, k & 1, k >> 1 & 1};
        ex_to_switches(x, [&](const char *n, bool o) { o ? (void)sw.insert(n) : (void)sw.erase(n); });
        const ex_vals y = ex_from_switches(on);
        CHECK(!memcmp(&x, &y, sizeof(x)) && !sw.count(""), "values %d", k);
    }
    sw = {"steer-strong", "steer-light"};
    CHECK(ex_from_switches(on).steer == EX_STEER_LIGHT, "several by hand: the lightest");
    if (FILE *const f = settings ? fopen(settings, "rb") : nullptr)
    {
        std::string s;
        char b[4096];
        for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0;)
            s.append(b, n);
        fclose(f);
        for (const char *n : {EX_STEER_SW[1], EX_STEER_SW[2], EX_STEER_SW[3], EX_WATER_SW, EX_REC_SW})
            CHECK(s.find("{ST_G_PATCH, \"" + std::string(n) + "\",") != std::string::npos, "settings.inc: %s", n);
    }
    else
        CHECK(false, "settings.inc not read");
    /* the way back */
    ex_back b = ex_back_from(4, 3, false);
    CHECK(b.page == 4 && b.row == 3, "back to the row");
    for (int p : {(int)MD_TR, (int)MD_TRO})
    {
        b = ex_back_from(p, 2, true);
        CHECK(b.page == 0 && b.row == 0, "from the Trainer: the main page");
    }
    b = ex_back_from(MD_EX, 2, false);
    CHECK(b.page == 0, "never itself");
    b = ex_back_from(MD_PAGES, 2, false);
    CHECK(b.page == 0, "never outside");
    /* the main page's hint clears the widest frame rates and format on its left */
    const float chips = 26.f + md_text_w(MF_STAT, "240 REAL", 2.f) + 44.f + 26.f + md_text_w(MF_STAT, "240 GEN", 2.f) + 56.f +
                        md_text_w(MF_STAT, "HDR 10-BIT", 2.f);
    const float ex = md_text_w(MF_FOOT, MD_EX_HINT, 2.f) + 32.f;
    CHECK(chips + 20.f < (float)(MD_W - 2 * MD_L) + 6.f - ex, "the hint: %.0f + %.0f of %d", (double)chips, (double)ex,
          MD_W - 2 * MD_L);
}

int main(int argc, char **argv)
{
    steering(), vehicle(), water(), recording(), page(argc > 1 ? argv[1] : nullptr);
    printf("extras_test%s: %ld checks, %d failed\n", G6_FSR4_F4 ? " (FSR4 build)" : "", g_checks, g_fail);
    return g_fail != 0;
}
