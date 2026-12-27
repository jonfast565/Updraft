// +--------------------------------------------------------------------------------------------------+
// | File:        Screen.h                                                                            |
// | Description: A terminal's screen with its history.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/terminal_screen/Cell.h"
#include "updraft/terminal_screen/Export.h"
#include "updraft/terminal_screen/Key.h"
#include "updraft/terminal_screen/Modifiers.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace updraft::terminal_screen
{

// A terminal's screen with its history. The output comes from another machine and may be anything: it can change what
// is shown here, and nothing else. It cannot reach the clipboard, and its title is only text.
class UPDRAFT_TERMINAL_SCREEN_EXPORT Screen
{
public:
    // One to a line: MSVC refuses several in one declaration of an exported class.
    static constexpr int kMinCols = 2;
    static constexpr int kMinRows = 1;
    static constexpr int kMaxCols = 1000;
    static constexpr int kMaxRows = 1000;
    static constexpr std::size_t kHistoryLines = 10000;
    static constexpr std::size_t kHistoryCells = 1000 * 1000;
    static constexpr std::size_t kMaxTitle = 200;

    explicit Screen(int cols = 80, int rows = 24);
    ~Screen();
    Screen(const Screen&) = delete;
    Screen& operator=(const Screen&) = delete;

    void write(std::string_view output);
    void resize(int cols, int rows);
    int cols() const;
    int rows() const;

    // Lines are numbered from the first one the terminal ever had; those before firstLine() are forgotten. The screen
    // itself is the last rows() of them.
    std::int64_t firstLine() const;
    std::int64_t screenLine() const; // the screen's top line

    std::int64_t endLine() const { return screenLine() + rows(); }

    Cell cell(std::int64_t line, int col) const;                                      // blank outside
    std::string text(std::int64_t line, int fromCol = 0, int toCol = kMaxCols) const; // without blanks at the end

    std::int64_t cursorLine() const;
    int cursorCol() const;
    bool cursorVisible() const;
    bool alternate() const; // a full-screen program: no history
    bool wantsMouse() const;
    const std::string& title() const;

    // What the user does, as the bytes the program expects; and what the terminal itself answers to a program's
    // questions.
    std::string key(Key k, Modifiers m = {});
    static std::string typed(std::string_view text, Modifiers m = {}); // ctrl: a control character for the first one
    std::string pasted(std::string_view text); // as typed, without control characters; marked where wanted
    std::string mouse(int row, int col, int button, bool down, Modifiers m = {}); // 0 = only moved; 4, 5 = wheel
    std::string takeReplies();

private:
    class Impl;

    static void append(std::string* out, char32_t c);
    static std::u32string characters(std::string_view s);

    std::unique_ptr<Impl> m;
};

} // namespace updraft::terminal_screen
