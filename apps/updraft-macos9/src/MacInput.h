// +--------------------------------------------------------------------------------------------------+
// | File:        MacInput.h                                                                          |
// | Description: The viewer's mouse and keys, put where the system's own drivers put theirs: the     |
// |              mouse into the system's variables, clicks and keys into its queue.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/WholeClicks.h"

#include <MacTypes.h>
#include <Quickdraw.h>

#include <cstdint>
#include <string>
#include "updraft/desk/Rect.h"

namespace updraft::macos9
{

// The viewer's mouse and keys, put where the system's own drivers put theirs: the mouse into the system's variables,
// clicks and keys into its queue. A timer does it, step by step, because a program that follows the mouse gives nobody
// the processor before the button is up.
class MacInput
{
public:
    MacInput() = default;

    ~MacInput() { stop(); }

    MacInput(const MacInput&) = delete;
    MacInput& operator=(const MacInput&) = delete;

    void start();
    static void stop(); // also before the program quits in any other way: a timer outlives it
    bool inject(const desk::InputEvent& event, int width, int height);
    static void alive();                   // this program has the processor
    static void watch(const Rect& button); // on the screen: a press there counts, whatever program is in front

    static bool pressed() { return s_pressed; }

private:
    enum class Do : std::uint8_t
    {
        Move,
        Down,
        Up,
        Key,
        Modifiers
    };

    struct Step
    {
        Do what;
        std::uint8_t code;
        std::int16_t modifiers;
        Point at;
        std::uint32_t message;
    };

    static constexpr int kSteps = 4096; // a power of two
    static constexpr long kEvery = 16;  // milliseconds

    bool act(const desk::InputEvent& event, int width, int height);
    bool button(fleet::MouseButton which, bool down);
    bool key(std::uint16_t usage, bool down);
    bool type(const std::string& utf8);
    void typeOne(unsigned char c);
    static int keyFor(unsigned char c, int modifiers); // -1: none has it with these
    static bool put(const Step& step);
    static const void* layout(); // the keyboard's 'KCHR'
    static unsigned long translated(int key, int modifiers);

    static void tick(); // takes and returns nothing, so it needs no `pascal`
    static void play();
    static void watchButton();
    static void freeFromMenu();
    static void moveTo(Point at);
    static void post(short what, const Step& step);
    static void mark(int key, bool down);
    static int queued(short what = 0); // events of the system's that nobody took yet

    legacy::WholeClicks m_clicks;
    Point m_at = {};
    int m_modifiers = 0;
    unsigned long m_dead = 0; // what a dead key left for the next

    static inline Step s_steps[kSteps];
    static inline volatile unsigned s_in = 0;
    static inline volatile unsigned s_out = 0;
    static inline volatile unsigned long s_alive = 0;
    static inline volatile unsigned long s_clicked = 0;
    static inline volatile unsigned long s_next = 0;
    static inline volatile bool s_running = false;
    static inline volatile bool s_pressed = false;
    static inline volatile bool s_down = false;
    static inline volatile bool s_wasDown = false;
    static inline Rect s_button = {};
};

} // namespace updraft::macos9
