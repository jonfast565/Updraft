// +--------------------------------------------------------------------------------------------------+
// | File:        TextPane.h                                                                          |
// | Description: Text to read, broken into lines and scrolled when there is more of it than room.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Window.h"

#include <string>
#include <vector>

namespace updraft::riscos
{

// Text to read, broken into lines and scrolled when there is more of it than room.
class TextPane : public Window
{
public:
    static constexpr int kLine = 36;

    TextPane(Window& in, int wide, bool scrolls, int paper);

    void show(const std::string& text, int from = 0); // from: this line at the top
    void place(const Box& at);

    int needs() const { return int(m_lines.size()) * kLine; }

    bool move(int code);

    static std::vector<std::string> broken(const std::string& text, int wide);

protected:
    void draw(const Box& part) override;
    void clicked(int icon, int button, int x, int y) override;

private:
    Window& m_in;
    int m_wide;
    int m_top = 0;
    std::string m_text;
    std::vector<std::string> m_lines;
};

} // namespace updraft::riscos
