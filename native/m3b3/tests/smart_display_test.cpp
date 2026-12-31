#include "../smart_display.h"
#include <cassert>
#include <initializer_list>
#include <cstdio>

int main()
{
    assert(smart_choice(false, false, false) == SMART_AUTO);
    assert(smart_choice(true, true, true) == SMART_MANUAL);
    assert(smart_choice(false, true, false) == SMART_LOCAL);
    assert(smart_choice(false, false, true) == SMART_REMOTE);
    for (double hz : {0., 24., 50., 59.94, 60., 100., 115., 125., 240.})
        assert(!smart_high_refresh(SMART_AUTO, false, true, hz));
    for (double hz : {119.87, 119.88, 120.0})
    {
        assert(smart_high_refresh(SMART_AUTO, false, true, hz));
        assert(!smart_high_refresh(SMART_AUTO, false, false, hz));
        assert(!smart_high_refresh(SMART_AUTO, true, true, hz));
        assert(smart_high_refresh(SMART_LOCAL, true, true, hz));
        assert(!smart_high_refresh(SMART_REMOTE, false, true, hz));
        assert(!smart_high_refresh(SMART_MANUAL, false, true, hz));
    }
    SmartPulse lease;
    assert(!lease.update(9, 0));
    assert(!lease.update(9, 9000));
    assert(!lease.update(0, 10000));
    assert(!lease.update(12, 12000));
    assert(lease.update(14, 14000));
    assert(lease.update(14, 21999));
    assert(!lease.update(14, 22000));
    assert(lease.update(23, 23000));
    assert(!lease.update(0, 23100));
    std::puts("Smart Auto display choices and session recovery passed");
}
