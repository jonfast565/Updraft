#include "SoundProbe.h"

#include <algorithm>
#include <cstdio>
#include <thread>

using namespace desktest;
using sound::SoundKind;
using sound::TestSoundDevices;

SoundProbe::SoundProbe(Rig& rig)
    : m_rig(rig)
{
    rig.host.whyNotSound.clear();
}

bool SoundProbe::begin()
{
    m_rig.v->sound().turn(SoundLine::Machine, true);

    for (int i = 0; i < 500; ++i)
    {
        if (m_rig.v->sound().state(SoundLine::Machine).step == SoundStep::On)
        {
            m_next = Clock::now();
            return true;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    return false;
}

void SoundProbe::step()
{
    for (; Clock::now() >= m_next; m_next += std::chrono::milliseconds(10))
    {
        tick();
    }
}

// Two seconds of tone, then one without.
void SoundProbe::tick()
{
    const int at = m_ticks++ % 300;

    if (at == 0)
    {
        m_rig.soundThere->setTone(SoundKind::Tap, 1000);
        m_since = Clock::now();
        m_heard = false;
    }
    else if (at == 200)
    {
        m_rig.soundThere->setTone(SoundKind::Tap, 0);
    }

    m_rig.soundThere->pump();
    m_rig.soundHere->pump();

    const bool tone = TestSoundDevices::amount(m_rig.soundHere->heard(), 1000) > 0.1;
    if (tone && !m_heard && at < 200)
    {
        m_heard = true;
        m_delays.push_back(std::chrono::duration<double, std::milli>(Clock::now() - m_since).count());
    }
    else if (!tone && m_heard && at < 200)
    {
        ++m_gaps;
    }
}

void SoundProbe::print(double seconds) const
{
    std::vector<double> delays = m_delays;

    std::ranges::sort(delays);
    std::printf("sound: %zu tones in %.0f s, %.0f ms to %.0f ms late, %d ms missing\n", delays.size(), seconds,
                delays.empty() ? 0.0 : delays.front(), delays.empty() ? 0.0 : delays.back(), m_gaps * 10);
}
