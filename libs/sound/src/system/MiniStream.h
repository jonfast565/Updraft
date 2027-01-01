// +--------------------------------------------------------------------------------------------------+
// | File:        MiniStream.h                                                                        |
// | Description: One device of miniaudio at work.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Mini.h"
#include "updraft/sound/SoundDevices.h"

#include <functional>
#include <memory>
#include <string>

namespace updraft::sound
{

// One device of miniaudio at work.
class MiniStream final : public SoundStream
{
public:
    struct Wants
    {
        ma_device_type type = ma_device_type_playback;
        const ma_device_id* device = nullptr; // null: the system's choice
        int channels = 1;
        SoundDevices::Take take;
        SoundDevices::Fill fill;
        std::function<void(ma_device_config&)> more; // what only one system has
    };

    explicit MiniStream(Wants wants)
        : m_wants(std::move(wants))
    {}

    ~MiniStream() override;

    std::string start(ma_context* context); // "" or why not

private:
    static void data(ma_device* device, void* out, const void* in, ma_uint32 frames);

    Wants m_wants;
    ma_device m_device{};
    bool m_open = false;
};

} // namespace updraft::sound
