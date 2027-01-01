// +--------------------------------------------------------------------------------------------------+
// | File:        SoundProbe.h                                                                        |
// | Description: How long the machine's sound takes to the viewer, and how often it breaks off on    |
// |              the way: a tone that comes and goes there is waited for here.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Rig.h"

#include <vector>

// How long the machine's sound takes to the viewer, and how often it breaks off on the way: a tone that comes and goes
// there is waited for here. Both sides' devices are made up, and go on as often as step() is called.
class SoundProbe
{
public:
    explicit SoundProbe(desktest::Rig& rig);
    bool begin();
    void step(); // as often as one likes: it keeps to the clock
    void print(double seconds) const;

private:
    void tick(); // 10 ms

    desktest::Rig& m_rig;
    desktest::Clock::time_point m_next{};
    desktest::Clock::time_point m_since{}; // the tone began there
    int m_ticks = 0;
    int m_gaps = 0;
    bool m_heard = false;
    std::vector<double> m_delays;
};
