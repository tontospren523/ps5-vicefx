#pragma once
#include "fg_down.h"

// The PSSR render and the final presentation have separate lifetimes. A late
// first frame may delay dispatch, but does not change the fixed ring capacity.
struct PssrExtent
{
    uint32_t width, height, packed_source;
};

// No TAA dimensions are required to allocate the bounded x2 store. A usable
// pair of images is required later, before the first dispatch.
static inline bool pssr_fg_can_start(bool ready, bool compact, bool extra_outputs, bool fsr3, bool legacy)
{
    return ready && compact && !extra_outputs && fsr3 && !legacy;
}

static inline int pssr_fg_extent(uint32_t mw, uint32_t mh, uint32_t dw, uint32_t dh,
                                 uint32_t ring_w, uint32_t ring_h, bool down, PssrExtent &out)
{
    out = {};
    if (dw < mw || dh < mh)
        return FG_SZ_SMALL;
    if (mw > FG_DOWN_MAXW || mh > FG_DOWN_MAXH)
        return FG_SZ_BIG;
    PssrExtent result = {};
    const int pick = fg_size_pick(mw, mh, ring_w, ring_h, down, &result.width, &result.height, &result.packed_source);
    if (pick == FG_SZ_OK || pick == FG_SZ_DOWN)
        out = result;
    return pick;
}

// A PSSR snapshot belongs to exactly one real frame. Reusing a slot after a
// resolution switch produces ghosting even when both images reduce to 1080p.
static inline bool pssr_fg_slot_matches(uint64_t frame, uint64_t tag, const PssrExtent &saved,
                                        const PssrExtent &wanted)
{
    return tag == frame && saved.width && saved.height && saved.width == wanted.width &&
           saved.height == wanted.height && saved.packed_source == wanted.packed_source;
}
