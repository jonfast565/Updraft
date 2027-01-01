#include "updraft/sound/SoundPlayer.h"

#include "updraft/sound/SoundFormat.h"

#include <algorithm>
#include <opus.h>
#include <utility>

namespace updraft::sound
{

void SoundPlayer::Gone::operator()(OpusDecoder* d) const
{
    opus_decoder_destroy(d);
}

SoundPlayer::SoundPlayer(int channels)
    : m_channels(channels),
      m_opus(opus_decoder_create(SoundFormat::kRate, channels, nullptr))
{}

SoundPlayer::~SoundPlayer() = default;

void SoundPlayer::onPlayed(Heard heard)
{
    m_heard = std::move(heard);
}

void SoundPlayer::push(std::uint32_t number, std::string packet)
{
    const std::lock_guard lock(m_lock);

    m_jitter.push(number, std::move(packet));
}

void SoundPlayer::clear()
{
    const std::lock_guard lock(m_lock);

    m_jitter.clear();
    m_ready.clear();
    m_used = 0;
    m_level.quiet();
}

void SoundPlayer::fill(std::int16_t* samples, std::size_t frames)
{
    const std::size_t want = frames * std::size_t(m_channels);

    {
        const std::lock_guard lock(m_lock);

        for (std::size_t done = 0; done < want;)
        {
            if (m_used == m_ready.size())
            {
                decodeNext();
            }

            const std::size_t some = std::min(want - done, m_ready.size() - m_used);

            std::copy_n(m_ready.begin() + std::ptrdiff_t(m_used), some, samples + done);
            m_used += some;
            done += some;
        }
    }

    m_gain.apply(samples, want);
    m_level.heard(samples, want);

    if (m_heard)
    {
        m_heard(samples, frames);
    }
}

void SoundPlayer::decodeNext()
{
    const JitterBuffer::Next next = m_jitter.pull();
    const bool packet = next.what == JitterBuffer::What::Packet;

    m_ready.assign(SoundFormat::kFrame * std::size_t(m_channels), 0);
    m_used = 0;

    if (!m_opus || next.what == JitterBuffer::What::Nothing)
    {
        return;
    }

    const int made =
        opus_decode(m_opus.get(), packet ? reinterpret_cast<const unsigned char*>(next.data.data()) : nullptr,
                    packet ? opus_int32(next.data.size()) : 0, m_ready.data(), int(SoundFormat::kFrame), 0);
    if (made != int(SoundFormat::kFrame))
    {
        std::ranges::fill(m_ready, std::int16_t(0)); // no sound of ours: what came over the network can be anything
    }
}

} // namespace updraft::sound
