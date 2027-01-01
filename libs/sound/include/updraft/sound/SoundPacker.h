// +--------------------------------------------------------------------------------------------------+
// | File:        SoundPacker.h                                                                       |
// | Description: Makes packets of 20 ms out of whatever a device hands over, in Opus.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sound/Export.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct OpusEncoder;

namespace updraft::sound
{

// Makes packets of 20 ms out of whatever a device hands over, in Opus.
class UPDRAFT_SOUND_EXPORT SoundPacker
{
public:
    static constexpr std::size_t kLargest = 1275; // bytes, as Opus says

    struct Options
    {
        int channels = 1;
        bool speech = true;   // else music and everything
        int bitrate = 32'000; // a second
    };

    explicit SoundPacker(const Options& options);
    ~SoundPacker();
    SoundPacker(const SoundPacker&) = delete;
    SoundPacker& operator=(const SoundPacker&) = delete;

    bool good() const { return m_opus != nullptr; }

    // `each`: looks at, or changes, every 20 ms before they are packed.
    void add(const std::int16_t* samples, std::size_t frames, const std::function<void(std::int16_t* frame)>& each,
             const std::function<void(std::string packet)>& out);

private:
    struct UPDRAFT_SOUND_EXPORT Gone
    {
        void operator()(OpusEncoder* e) const;
    };

    Options m_opt;
    std::unique_ptr<OpusEncoder, Gone> m_opus;
    std::vector<std::int16_t> m_rest;
};

} // namespace updraft::sound
