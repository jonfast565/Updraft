#include "updraft/sound/TestSoundDevices.h"

#include "updraft/sound/SoundFormat.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace updraft::sound
{

class TestSoundDevices::Running final : public SoundStream
{
public:
    Running(TestSoundDevices& devices, int id)
        : m_devices(devices),
          m_id(id)
    {}

    ~Running() override { m_devices.remove(m_id); }

private:
    TestSoundDevices& m_devices;
    int m_id;
};

std::string TestSoundDevices::problem(SoundKind kind)
{
    const std::lock_guard lock(m_lock);

    return m_problems[kind];
}

std::vector<SoundDevice> TestSoundDevices::list(SoundKind kind)
{
    if (kind == SoundKind::Listen)
    {
        return { { "mic", "Microphone", true }, { "headset", "Headset", false } };
    }

    return { { "speakers", "Speakers", true }, { "screen", "Display", false } };
}

std::unique_ptr<SoundStream> TestSoundDevices::take(SoundKind kind, const std::string& device, int channels, Take to,
                                                    std::string* why)
{
    return add({ kind, channels, std::move(to), {} }, device, why);
}

std::unique_ptr<SoundStream> TestSoundDevices::play(const std::string& device, int channels, Fill from,
                                                    std::string* why)
{
    return add({ SoundKind::Play, channels, {}, std::move(from) }, device, why);
}

std::unique_ptr<SoundStream> TestSoundDevices::add(One one, const std::string& device, std::string* why)
{
    const std::lock_guard lock(m_lock);

    *why = m_problems[one.kind];
    if (!why->empty())
    {
        return nullptr;
    }

    m_devices[one.kind] = device;
    m_running.emplace(++m_last, std::move(one));
    return std::make_unique<Running>(*this, m_last);
}

void TestSoundDevices::remove(int id)
{
    const std::lock_guard lock(m_lock);

    m_running.erase(id);
}

void TestSoundDevices::setProblem(SoundKind kind, const std::string& why)
{
    const std::lock_guard lock(m_lock);

    m_problems[kind] = why;
}

void TestSoundDevices::setTone(SoundKind kind, double hertz, double volume)
{
    const std::lock_guard lock(m_lock);

    m_tones[kind] = { hertz, volume };
}

bool TestSoundDevices::runs(SoundKind kind)
{
    const std::lock_guard lock(m_lock);

    const auto same = [kind](const auto& one)
    {
        return one.second.kind == kind;
    };

    return std::ranges::any_of(m_running, same);
}

std::string TestSoundDevices::device(SoundKind kind)
{
    const std::lock_guard lock(m_lock);

    return m_devices[kind];
}

void TestSoundDevices::pump()
{
    constexpr std::size_t kSome = SoundFormat::kFrame / 2;
    constexpr std::size_t kWay = 2400; // samples from the loudspeaker to the microphone: 50 ms
    const std::lock_guard lock(m_lock);
    std::vector<double> out(kSome, 0.0);

    for (auto& [id, one] : m_running)
    {
        std::vector<std::int16_t> samples(kSome * std::size_t(one.channels));

        if (!one.from)
        {
            continue;
        }

        one.from(samples.data(), kSome);

        for (std::size_t i = 0; i < kSome; ++i)
        {
            out[i] += samples[i * std::size_t(one.channels)];
            m_played.push_back(samples[i * std::size_t(one.channels)]);
        }
    }

    for (const double s : out)
    {
        m_room.push_back(std::int16_t(std::clamp(s, -32768.0, 32767.0)));
    }

    for (auto& [id, one] : m_running)
    {
        if (!one.to)
        {
            continue;
        }

        const Tone tone = m_tones[one.kind];
        std::vector<std::int16_t> samples;

        for (std::size_t i = 0; i < kSome; ++i)
        {
            const double at = 2 * std::numbers::pi * tone.hertz * double(m_time + i) / SoundFormat::kRate;
            const double echo = one.kind == SoundKind::Tap      ? out[i]
                                : m_room.size() >= kWay + kSome ? 0.4 * m_room[m_room.size() - kWay - kSome + i]
                                                                : 0;
            const double s = std::clamp(tone.volume * 32767 * std::sin(at) + echo, -32768.0, 32767.0);

            samples.insert(samples.end(), std::size_t(one.channels), std::int16_t(s));
        }

        one.to(samples.data(), kSome);
    }

    m_time += kSome;

    if (m_room.size() > 10 * kWay)
    {
        m_room.erase(m_room.begin(), m_room.end() - std::ptrdiff_t(2 * kWay));
    }
}

std::vector<std::int16_t> TestSoundDevices::heard()
{
    const std::lock_guard lock(m_lock);

    return std::exchange(m_played, {});
}

double TestSoundDevices::amount(const std::vector<std::int16_t>& samples, double hertz)
{
    double a = 0;
    double b = 0;

    for (std::size_t i = 0; i < samples.size(); ++i)
    {
        const double at = 2 * std::numbers::pi * hertz * double(i) / SoundFormat::kRate;

        a += samples[i] * std::sin(at);
        b += samples[i] * std::cos(at);
    }

    return samples.empty() ? 0 : 2 * std::hypot(a, b) / double(samples.size()) / 32767;
}

} // namespace updraft::sound
