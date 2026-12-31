/* game_pick.inc (included by ps5fg.c) - which of the known game builds is running (game_build.h). Asked first in
 * one_patch_game, before a byte is written. The title id is the process's (find_game); the build is told by the code:
 * both import stubs the hooks need (RegisterBuffers2, SetFlip) must be a jump through the slot of the same build. A
 * backport patches bytes elsewhere, so it is still known. Anything else is refused, with the reason in the log. */
#define GB_PICK_TRIES 100        /* x 30 ms (m2inj's poll): code that is readable but no known build's, before it is refused */
#define GB_PICK_EMPTY_TRIES 2000 /* the same while a place still reads zeros: its page may not be loaded yet (PR 41) */
static int g_gb_refused; /* 1: refused for this reason (the message on screen) */
static const uint32_t GB_STUB[2] = {0x8f678e0u, 0x8f69210u}, GB_SLOT[2] = {0xa3eaa28u, 0xa3eb6c0u};

/* the build whose stubs are there: >= 0, -1 = readable but none, -2 = not readable yet, -3 = none so far, and a known
 * build's stub still reads zeros. seen: the bytes at each build's stubs */
static int gb_by_code(pid_t pid, uintptr_t base, uint8_t seen[GB_COUNT][2][6]) {
    int some = 0, empty = 0;
    for (int b = 0; b < GB_COUNT; b++) {
        int ok = 0;
        for (int k = 0; k < 2; k++) {
            uint8_t *const s = seen[b][k];
            const uint32_t at = gb_va_in(b, GB_STUB[k]);
            int32_t d;
            if (rd(pid, base + at, s, 6) != 0)
                return -2;
            int any = 0;
            for (int i = 0; i < 6; i++)
                any |= s[i];
            some |= any, empty += !any;
            memcpy(&d, s + 2, 4);
            ok += s[0] == 0xff && s[1] == 0x25 && at + 6u + (uint32_t)d == gb_va_in(b, GB_SLOT[k]);
        }
        if (ok == 2)
            return b;
    }
    return !some ? -2 : empty ? -3 : -1;
}

/* 1: known (g_gb set, said once a game process); 0: not readable yet; -1: refused */
static int gb_pick(pid_t pid, uintptr_t base) {
    static pid_t known, odd;
    static int tries;
    if (known == pid)
        return 1;
    uint8_t seen[GB_COUNT][2][6] = {{{0}}};
    const int b = gb_by_code(pid, base, seen);
    if (b == -2)
        return 0;
    if (b < 0) {
        if (odd != pid)
            odd = pid, tries = 0;
        if (++tries < (b == -3 ? GB_PICK_EMPTY_TRIES : GB_PICK_TRIES))
            return 0;
        g_gb_refused = 1;
        out("game check: %s runs a build this payload does not know - it knows " GB_KNOWN_TEXT GB_KNOWN_MORE
            ". Nothing is written and frame generation stays off.\n", gb_title());
        for (int i = 0; i < GB_COUNT; i++) {
            const uint8_t *const x = seen[i][0], *const y = seen[i][1];
            out("game check: asked %d times; were it %s, both would start with ff 25: %#x reads %02x %02x %02x %02x %02x "
                "%02x, %#x reads %02x %02x %02x %02x %02x %02x (the game is at %#lx)\n", tries, GB_VERSIONS[i],
                gb_va_in(i, GB_STUB[0]), x[0], x[1], x[2], x[3], x[4], x[5], gb_va_in(i, GB_STUB[1]), y[0], y[1], y[2],
                y[3], y[4], y[5], (unsigned long)base);
        }
        return -1;
    }
    if (odd == pid && tries > 1)
        out("game check: the code that tells the build was there at look %d\n", tries + 1);
    g_gb = b;
    g_gb_refused = 0;
    known = pid;
    out("game check: %s, build %s (told by its code)%s\n", gb_title(), gb_version(),
        g_gb == GB_0102 ? "" : " - places of our own code and data are named below as on 01.002.001");
    return 1;
}
