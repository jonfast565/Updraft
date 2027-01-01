// +--------------------------------------------------------------------------------------------------+
// | File:        SoundPlayer.h                                                                       |
// | Description: Packets in, as the network brings them; even sound out, as a device asks for it.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sound/Export.h"
#include "updraft/sound/JitterBuffer.h"
#include "updraft/sound/SoundGain.h"
#include "updraft/sound/SoundLevel.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct OpusDecoder;

namespace updraft::sound
{

// Packets in, as the network brings them; even sound out, as a device asks for it.
class UPDRAFT_SOUND_EXPORT SoundPlayer
{
public:
    using Heard = std::function<void(const std::int16_t* samples, std::size_t frames)>;

    explicit SoundPlayer(int channels);
    ~SoundPlayer();
    SoundPlayer(const SoundPlayer&) = delete;
    SoundPlayer& operator=(const SoundPlayer&) = delete;

    void push(std::uint32_t number, std::string packet);
    void fill(std::int16_t* samples, std::size_t frames); // on the device's thread
    void clear();
    void onPlayed(Heard heard); // what really comes out, for an EchoFilter; set before the device starts

    SoundGain& gain() { return m_gain; }

    double level() const { return m_level.now(); }

    int channels() const { return m_channels; }

private:
    struct UPDRAFT_SOUND_EXPORT Gone
    {
        void operator()(OpusDecoder* d) const;
    };

    void decodeNext(); // into m_ready

    int m_channels;
    SoundGain m_gain;
    SoundLevel m_level;
    Heard m_heard;

    std::mutex m_lock; // the rest
    JitterBuffer m_jitter;
    std::unique_ptr<OpusDecoder, Gone> m_opus;
    std::vector<std::int16_t> m_ready;
    std::size_t m_used = 0; // of m_ready
};

} // namespace updraft::sound
