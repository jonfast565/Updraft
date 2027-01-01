// +--------------------------------------------------------------------------------------------------+
// | File:        PretendScreen.h                                                                     |
// | Description: The screen of an old computer that is only memory, with someone in front of it who  |
// |              answers as the test says.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The screen of an old computer that is only memory, with somebody in front of it who answers as the test says.
#include "updraft/legacy/Screen.h"

#include <chrono>
#include <cstddef>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace updraft::test
{

class PretendScreen : public legacy::Screen
{
public:
    explicit PretendScreen(int width = 200, int height = 130, Layout layout = Layout::Bits8)
        : m_shape{ width, height, layout, {} }
    {
        for (std::uint32_t i = 0; i < 256; ++i)
        {
            m_shape.palette.push_back(i * 0x010203u & 0xFFFFFF);
        }

        const int bits = layout == Layout::Bits1       ? 1
                         : layout == Layout::Bits2     ? 2
                         : layout == Layout::Bits4     ? 4
                         : layout == Layout::Bits8     ? 8
                         : layout == Layout::Rgb555Big ? 16
                         : layout == Layout::Bgr24     ? 24
                                                       : 32;

        m_stride = (width * bits + 31) / 32 * 4;
        m_memory.assign(std::size_t(m_stride * height), 0);

        for (std::size_t i = 0; i < m_memory.size(); ++i)
        {
            m_memory[i] = std::uint8_t(i / 7 * 13);
        }
    }

    std::string backend() const override { return "pretend"; }

    std::string problem(bool control) override
    {
        const std::lock_guard guard(lock);

        return !trouble.empty() ? trouble : control ? noControl : "";
    }

    Answer ask(const Question& q) override
    {
        const std::lock_guard guard(lock);

        asked.push_back(q.who + " wants to " + q.what);
        return answer;
    }

    std::optional<Banner> seen() // what stands over everything, as the test's own thread may ask
    {
        const std::lock_guard guard(lock);

        return visible ? std::optional(banner) : std::nullopt;
    }

    void show(const Banner& b) override
    {
        const std::lock_guard guard(lock);

        banner = b;
        visible = true;
    }

    void hide() override
    {
        const std::lock_guard guard(lock);

        visible = false;
    }

    bool ended() override
    {
        const std::lock_guard guard(lock);

        return endUsed;
    }

    void idle(int ms) override
    {
        if (ms > 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        }
    }

    std::uint64_t milliseconds() const override
    {
        if (manual)
        {
            return time;
        }

        return std::uint64_t(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
                .count());
    }

    Shape shape() override
    {
        const std::lock_guard guard(lock);

        return m_shape;
    }

    const std::uint8_t* rows(int from, int count, int* stride) override
    {
        const std::lock_guard guard(lock);
        *stride = m_stride;

        m_rows.assign(m_memory.begin() + from * m_stride, m_memory.begin() + (from + count) * m_stride);
        ++reads;
        time += readTakes;
        return unreadable ? nullptr : m_rows.data();
    }

    bool inject(const desk::InputEvent& e) override
    {
        const std::lock_guard guard(lock);

        if (e.kind == desk::InputEvent::Kind::Scroll)
        {
            return false;
        }

        input.push_back(e);
        return true;
    }

    void set(int x, int y, std::uint8_t value)
    {
        const std::lock_guard guard(lock);

        m_memory[std::size_t(y * m_stride + x)] = value;
    }

    void colours(std::vector<std::uint32_t> palette)
    {
        const std::lock_guard guard(lock);

        m_shape.palette = std::move(palette);
    }

    // What a viewer should see there: only for eight bits.
    std::uint32_t pixel(int x, int y)
    {
        const std::lock_guard guard(lock);

        return m_shape.palette[m_memory[std::size_t(y * m_stride + x)]];
    }

    std::vector<desk::InputEvent> inputs()
    {
        const std::lock_guard guard(lock);

        return input;
    }

    bool holdsNothing()
    {
        int down = 0;

        for (const auto& e : inputs())
        {
            if (e.kind == desk::InputEvent::Kind::Key || e.kind == desk::InputEvent::Kind::Button)
            {
                down += e.down ? 1 : -1;
            }
        }

        return down == 0;
    }

    std::mutex lock;
    std::string trouble;
    std::string noControl;
    std::vector<std::string> asked;
    Answer answer = Answer::Allowed;
    Banner banner;
    bool visible = false;
    bool endUsed = false;
    bool unreadable = false;
    bool manual = false;
    std::uint64_t time = 1000;
    std::uint64_t readTakes = 0;
    int reads = 0;
    std::vector<desk::InputEvent> input;

private:
    Shape m_shape;
    int m_stride = 0;
    std::vector<std::uint8_t> m_memory;
    std::vector<std::uint8_t> m_rows;
};

} // namespace updraft::test
