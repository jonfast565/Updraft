// +--------------------------------------------------------------------------------------------------+
// | File:        FarScreen.h                                                                         |
// | Description: A screen that only a program in the session of whoever is signed in can see, for a  |
// |              client that runs outside of it: a helper there (ScreenServer) does what this is     |
// |              asked.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Screen.h"
#include "updraft/legacy/ScreenCall.h"
#include "updraft/stuffit/Stream.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace updraft::legacy
{

// A screen that only a program in the session of whoever is signed in can see, for a client that runs outside of it: a
// helper there (ScreenServer) does what this is asked. It is started when somebody wants the screen and ends with the
// session. What it says is checked: it runs with the person's rights, and the client with more.
class UPDRAFT_LEGACY_EXPORT FarScreen : public Screen
{
public:
    // The line to a helper, and the memory that both have, where it puts the rows.
    struct Helper
    {
        std::unique_ptr<Stream> line;
        const std::uint8_t* memory = nullptr;
        std::size_t size = 0;
    };

    // What the client's system does for it.
    struct Ground
    {
        std::function<std::optional<Helper>()> start; // none: nobody is signed in, or it can't be started
        std::function<void()> stop;                   // its memory isn't used any more
        std::function<std::uint64_t()> milliseconds;
        std::function<void(int milliseconds)> rest;
    };

    explicit FarScreen(Ground ground)
        : m_ground(std::move(ground))
    {}

    ~FarScreen() override;

    std::string backend() const override { return "macosx"; }

    std::string problem(bool control) override;
    Answer ask(const Question& question) override;
    void show(const Banner& banner) override;
    void hide() override;

    bool ended() override { return m_ended; }

    void idle(int milliseconds) override;

    std::uint64_t milliseconds() const override { return m_ground.milliseconds(); }

    Shape shape() override;
    const std::uint8_t* rows(int from, int count, int* stride) override;
    bool inject(const desk::InputEvent& event) override;

    static constexpr int kLargest = 16384; // pixels a side
    static constexpr std::size_t kMemory = std::size_t(kLargest) * kMostRows * 4;

private:
    bool there(); // starts it, if there is none
    std::optional<std::string> call(ScreenCall::About about, std::string text = {});
    void drop();

    static constexpr std::uint64_t kAgain = 5000; // milliseconds between two attempts to start it

    Ground m_ground;
    std::optional<Helper> m_helper;
    std::uint64_t m_triedAt = 0;
    bool m_gone = false; // it was there, and ended in the middle of a session
    bool m_ended = false;
    Banner m_banner;
    Shape m_shape;
};

} // namespace updraft::legacy
