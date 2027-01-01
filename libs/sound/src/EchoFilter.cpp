#include "updraft/sound/EchoFilter.h"

#include "updraft/sound/SoundFormat.h"

#include <algorithm>
#include <cstdlib>
#include <speex/speex_echo.h>
#include <speex/speex_preprocess.h>
#include <utility>

namespace updraft::sound
{

struct EchoFilter::Speex
{
    Speex(int channels, bool speech)
        : echo(speex_echo_state_init_mc(int(SoundFormat::kFrame), kTail, channels, 1))
    {
        int rate = SoundFormat::kRate;

        speex_echo_ctl(echo, SPEEX_ECHO_SET_SAMPLING_RATE, &rate);

        if (speech && channels == 1)
        {
            voice = speex_preprocess_state_init(int(SoundFormat::kFrame), rate);
            speex_preprocess_ctl(voice, SPEEX_PREPROCESS_SET_ECHO_STATE, echo);
        }
    }

    ~Speex()
    {
        if (voice)
        {
            speex_preprocess_state_destroy(voice);
        }

        speex_echo_state_destroy(echo);
    }

    Speex(const Speex&) = delete;
    Speex& operator=(const Speex&) = delete;

    static constexpr int kTail = SoundFormat::kRate / 4; // how long after it was played an echo may come

    SpeexEchoState* echo;
    SpeexPreprocessState* voice = nullptr;
};

EchoFilter::EchoFilter(const Options& options)
    : m_opt(options),
      m_speex(std::make_unique<Speex>(options.channels, options.speech))
{}

EchoFilter::~EchoFilter() = default;

void EchoFilter::played(const std::int16_t* samples, std::size_t frames, int channels)
{
    constexpr int kUnused = 10;      // nobody listens: nothing is kept for them
    constexpr std::size_t kMost = 8; // packets
    const std::lock_guard lock(m_lock);

    if (m_idle == 0 || ++m_idle > kUnused * 3)
    {
        m_far.clear();
        m_rest.clear();
        m_owed = 0;
        m_runs = false;
        return;
    }

    for (std::size_t i = 0; i < frames; ++i)
    {
        int sum = 0;

        for (int c = 0; c < channels; ++c)
        {
            sum += samples[i * std::size_t(channels) + std::size_t(c)];
        }

        m_rest.push_back(std::int16_t(sum / channels));

        if (m_rest.size() < SoundFormat::kFrame)
        {
            continue;
        }

        if (m_owed > 0)
        {
            --m_owed;
            m_rest.clear();
        }
        else
        {
            m_far.push_back(std::exchange(m_rest, {}));
        }
    }

    while (m_far.size() > kMost)
    {
        m_far.pop_front();
    }
}

bool EchoFilter::nextPlayed(Packet* out)
{
    constexpr int kAudible = 30;
    constexpr int kRings = 50; // packets: one second

    out->assign(SoundFormat::kFrame, 0);

    if (!m_far.empty())
    {
        m_runs = true;

        *out = std::move(m_far.front());

        m_far.pop_front();
    }
    else if (m_runs)
    {
        ++m_owed;
    }

    const auto loud = [](std::int16_t s)
    {
        return std::abs(int(s)) > kAudible;
    };

    m_quiet = std::ranges::any_of(*out, loud) ? 0 : std::min(m_quiet + 1, 1000);
    return m_quiet < kRings;
}

void EchoFilter::clean(std::int16_t* frame)
{
    constexpr std::size_t kLongGone = 10;
    const std::size_t whole = SoundFormat::kFrame * std::size_t(m_opt.channels);
    const std::lock_guard lock(m_lock);

    m_idle = 1; // somebody listens
    m_near.emplace_back(frame, frame + whole);

    Packet heard(whole);

    if (m_near.size() > m_opt.late)
    {
        heard = std::move(m_near.front());
        m_near.pop_front();
    }

    Packet far;
    const bool echoes = nextPlayed(&far);

    if (m_owed > kLongGone)
    {
        m_owed = 0; // the loudspeaker stopped
        m_runs = false;
    }

    if (echoes)
    {
        Packet out(whole);

        speex_echo_cancellation(m_speex->echo, heard.data(), far.data(), out.data());

        if (m_speex->voice)
        {
            speex_preprocess_run(m_speex->voice, out.data());
        }

        heard = std::move(out);
    }

    std::ranges::copy(heard, frame);
}

} // namespace updraft::sound
