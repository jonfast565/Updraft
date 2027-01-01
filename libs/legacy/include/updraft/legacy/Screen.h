// +--------------------------------------------------------------------------------------------------+
// | File:        Screen.h                                                                            |
// | Description: The main screen of an old system, for a desktop session (legacy::Desk), and what    |
// |              the person in front of it is asked and told.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/InputEvent.h"
#include "updraft/legacy/Export.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::legacy
{

// The main screen of an old system, for a desktop session (legacy::Desk), and what the person in front of it is asked
// and told. One thing at a time: nothing here comes by itself, and everybody else gets the processor in idle().
class UPDRAFT_LEGACY_EXPORT Screen
{
public:
    // How the system's own picture of it is kept: numbers of the palette from the highest bit, 5 bits a colour in a
    // big-endian word, or bytes.
    enum class Layout
    {
        Bits1,
        Bits2,
        Bits4,
        Bits8,
        Rgb555Big,
        Xrgb32,
        Bgr24
    };

    struct Shape
    {
        int width = 0;
        int height = 0;
        Layout layout = Layout::Bits8;
        std::vector<std::uint32_t> palette = {}; // 0x00RRGGBB, for the first four
        bool operator==(const Shape&) const = default;
    };

    struct Question
    {
        std::string who;
        std::string what;
        int seconds = 30;
        bool narrows = false; // "Only see" is an answer, too
    }; // "Kim (kim)", "see and control this screen"
    enum class Answer
    {
        Denied,
        Allowed,
        OnlySeeing,
        Silent
    }; // Silent: nobody answered in that time

    struct Banner
    {
        // `code`: six digits the viewer sees too, "" = nobody is there yet
        std::string who;
        std::string what;
        std::string code;
        int minutes = 0; // left
        bool operator==(const Banner&) const = default;
    };

    virtual ~Screen() = default;
    virtual std::string backend() const = 0; // "macos9", "gdi"
    // Why it can't be shown (or controlled) now, as the agent says it: "locked", "no-user", "view-unsupported",
    // "control-unsupported"; "" = it can.
    virtual std::string problem(bool control) = 0;

    virtual Answer ask(const Question& question) = 0; // to refuse is what Return and Escape do
    virtual void show(const Banner& banner) = 0;      // stays in view until hide(), with a button that ends the session
    virtual void hide() = 0;
    virtual bool ended() = 0;                       // that button was used
    virtual void idle(int milliseconds) = 0;        // for the person, the system and all other programs
    virtual std::uint64_t milliseconds() const = 0; // of a clock that nobody sets

    virtual Shape shape() = 0; // as it is now; an empty one = it can't be read
    // Some rows, with the pointer drawn in, until the next call; null = they can't be read. `stride`: bytes from one
    // row to the next.
    virtual const std::uint8_t* rows(int from, int count, int* stride) = 0;
    static constexpr int kMostRows = 64;

    virtual bool inject(const desk::InputEvent& event) = 0; // false: this system can't do that
};

} // namespace updraft::legacy
