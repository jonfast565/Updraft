#include "updraft/sound/SoundSender.h"

#include "updraft/sound/EchoFilter.h"
#include "updraft/sound/SoundFormat.h"

#include <chrono>
#include <utility>

namespace updraft::sound
{

SoundSender::SoundSender(const SoundPacker::Options& options, Send send, EchoFilter* echo)
    : m_channels(std::size_t(options.channels)),
      m_send(std::move(send)),
      m_echo(echo),
      m_packer(options)
{
    const auto work = [this]
    {
        run();
    };

    m_thread.start(work);
}

SoundSender::~SoundSender()
{
    m_thread.stop();
}

void SoundSender::take(const std::int16_t* samples, std::size_t frames)
{
    constexpr std::size_t kMost = 15 * SoundFormat::kFrame; // 300 ms
    {
        const std::lock_guard lock(m_lock);

        if (m_waiting.size() > kMost * m_channels)
        {
            m_waiting.clear();
        }

        m_waiting.insert(m_waiting.end(), samples, samples + frames * m_channels);
    }

    m_thread.wakeUp();
}

void SoundSender::change(std::int16_t* frame)
{
    if (m_echo)
    {
        m_echo->clean(frame);
    }

    m_gain.apply(frame, SoundFormat::kFrame * m_channels);
    m_level.heard(frame, SoundFormat::kFrame * m_channels);
}

void SoundSender::run()
{
    const auto each = [this](std::int16_t* frame)
    {
        change(frame);
    };

    const auto out = [this](std::string packet)
    {
        m_send(m_number++, std::move(packet));
    };

    while (m_thread.waitForWake(std::chrono::milliseconds(200)))
    {
        std::vector<std::int16_t> some;

        {
            const std::lock_guard lock(m_lock);

            some.swap(m_waiting);
        }

        m_packer.add(some.data(), some.size() / m_channels, each, out);
    }
}

} // namespace updraft::sound
