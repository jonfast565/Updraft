// +--------------------------------------------------------------------------------------------------+
// | File:        MacInput.h                                                                          |
// | Description: The viewer's mouse and keys, given to Mac OS X as if they came from this Mac's own. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/HeldInput.h"
#include "updraft/desk/InputEvent.h"

#include <ApplicationServices/ApplicationServices.h>

#include <cstdint>
#include <string>

namespace updraft::macosx
{

// The viewer's mouse and keys, given to Mac OS X as if they came from this Mac's own.
class MacInput
{
public:
    MacInput();
    ~MacInput();

    MacInput(const MacInput&) = delete;
    MacInput& operator=(const MacInput&) = delete;

    static bool allowed(); // since 10.14 a person has to allow it in the system's settings

    bool inject(const desk::InputEvent& event);
    void release(); // what is still held down

private:
    bool post(const desk::InputEvent& e);
    bool send(CGEventRef event);
    bool move(const desk::InputEvent& e);
    bool button(const desk::InputEvent& e);
    bool scroll(const desk::InputEvent& e);
    bool key(const desk::InputEvent& e);
    bool text(const std::string& utf8);
    static CGEventFlags flagFor(std::uint16_t usage);

    CGEventSourceRef m_source;
    desk::HeldInput m_held;
    CGPoint m_at;
    CGPoint m_clickAt;
    CGEventFlags m_flags = 0;
    CGMouseButton m_lastButton = kCGMouseButtonLeft;
    unsigned m_buttons = 0;
    int m_clicks = 0;
    std::uint64_t m_clicked = 0;
};

} // namespace updraft::macosx
