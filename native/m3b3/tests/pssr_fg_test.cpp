#include "../pssr_fg.h"
#include <cassert>
#include <cstdio>

int main()
{
    for (unsigned mask = 0; mask < 32; ++mask)
        assert(pssr_fg_can_start(mask & 1, mask & 2, mask & 4, mask & 8, mask & 16) == (mask == 11));

    // At startup the view can exist before the first real frame arrives.
    PssrExtent size = {1, 1, 1};
    auto resize = [&](unsigned w, unsigned h, unsigned dw, unsigned dh, bool down = true) {
        return pssr_fg_extent(w, h, dw, dh, 1920, 1080, down, size);
    };
    assert(resize(0, 0, 0, 0) == FG_SZ_SMALL);
    assert(!size.width && !size.height && !size.packed_source);
    assert(resize(2560, 1440, 2560, 1440) == FG_SZ_DOWN);
    assert(size.width == 1920 && size.height == 1080 && size.packed_source == ((2560u << 16) | 1440u));
    const auto pro = size;
    float velocity[] = {12.f, -4.f};
    int bad = 0, large = 0;
    fg_down_mv(velocity, pro.packed_source >> 16, pro.width, &bad, &large);
    assert(!bad && !large && velocity[0] == 9.f && velocity[1] == -3.f);
    assert(fg_down_hi(1919, 2560, 1920) == 2559);
    assert(fg_down_hi(1079, 1440, 1080) == 1439);

    assert(pssr_fg_slot_matches(7, 7, pro, pro));
    assert(!pssr_fg_slot_matches(7, 4, pro, pro));
    assert(!pssr_fg_slot_matches(7, 7, {}, {}));
    assert(resize(1920, 1080, 1920, 1080) == FG_SZ_OK && !size.packed_source);
    assert(!pssr_fg_slot_matches(7, 7, pro, size));
    assert(resize(1344, 756, 1344, 756) == FG_SZ_OK && size.width == 1344 && size.height == 756);
    assert(resize(2560, 1440, 1920, 1080) == FG_SZ_SMALL);
    assert(resize(2560, 1440, 2560, 1440, false) == FG_SZ_BIG);
    assert(resize(2560, 1080, 2560, 1080) == FG_SZ_BIG);
    assert(resize(3840, 2160, 3840, 2160) == FG_SZ_BIG);
    assert(!size.width && !size.height && !size.packed_source);
    std::puts("PSSR launch, motion/depth sizing and frame history passed");
}
