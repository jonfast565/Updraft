#pragma once
#include <string>
#include <string_view>

namespace updraft::terminal_screen {

// What stands between another machine's output and libvterm, which trusts it: with too many parameters it writes past
// its own state, and it can be made to repeat nothing for ever. Only whole sequences of a sane size come through. Titles
// are taken out, and other strings (clipboard, device control, ...) are dropped.
class Guard {
public:
    static constexpr std::size_t kMaxSequence = 256, kMaxString = 1024, kMaxValues = 16, kMaxDigits = 4;

    // What may go on. The end of a sequence that has only begun waits here for its rest. `cols`: the most a character
    // is worth repeating.
    std::string pass(std::string_view output, int cols);
    bool takeTitle(std::string *title);       // the last one set since, if any; as it came

private:
    enum class In { Text, Escape, Control, Command, Skipped };

    void take(char c);
    void text(char c);
    void escape(char c);
    void control(char c);                     // CSI ... final byte
    void string(char c);                      // OSC, and those that are skipped, up to BEL or ESC backslash
    void finishControl(char final);
    void finishString();
    void begin(In in);
    static bool bounded(std::string *parameters);

    In m_in = In::Text;
    std::string m_sequence, m_out, m_title, m_last;     // m_last: the last whole character, for "repeat"
    bool m_tooLong = false, m_escapeInString = false, m_hasTitle = false;
    int m_cols = 0;
};

} // namespace updraft::terminal_screen
