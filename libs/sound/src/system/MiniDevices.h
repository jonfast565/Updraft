// +--------------------------------------------------------------------------------------------------+
// | File:        MiniDevices.h                                                                       |
// | Description: Loudspeakers and microphones through miniaudio, as every desktop system has them.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Mini.h"
#include "updraft/sound/SoundDevices.h"

#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace updraft::sound
{

// Loudspeakers and microphones through miniaudio, as every desktop system has them. What a system plays is heard in
// a way of its own on each, which is for the classes on this one.
class MiniDevices : public SoundDevices
{
public:
    ~MiniDevices() override;

    std::string problem(SoundKind kind) override;
    std::vector<SoundDevice> list(SoundKind kind) override;
    std::unique_ptr<SoundStream> take(SoundKind kind, const std::string& device, int channels, Take to,
                                      std::string* why) override;
    std::unique_ptr<SoundStream> play(const std::string& device, int channels, Fill from, std::string* why) override;

protected:
    virtual std::unique_ptr<SoundStream> tap(const std::string& device, int channels, Take to, std::string* why) = 0;

    ma_context* context(); // null: this computer has no sound
    std::optional<ma_device_id> find(SoundKind kind,
                                     const std::string& device); // none: it is gone, or none was asked for

private:
    std::vector<std::pair<ma_device_id, SoundDevice>> all(SoundKind kind);

    std::mutex m_lock;
    ma_context m_context{};
    bool m_tried = false;
    bool m_there = false;
};

} // namespace updraft::sound
