#include "updraft/terminal_screen/Cell.h"
#include "updraft/terminal_screen/Colour.h"
#include "updraft/terminal_screen/Key.h"
#include "updraft/terminal_screen/Modifiers.h"
#include "updraft/terminal_screen/Screen.h"

#include "Guard.h"
#include "updraft/base/Text.h"

#include <vterm.h>

#include <algorithm>
#include <deque>
#include <utility>
#include <vector>

namespace updraft::terminal_screen
{

namespace
{

constexpr std::size_t kMaxReplies = 64 * 1024; // to a program that asks without reading the answers

VTermModifier vt(Modifiers m)
{
    return VTermModifier((m.shift ? VTERM_MOD_SHIFT : 0) | (m.alt ? VTERM_MOD_ALT : 0) | (m.ctrl ? VTERM_MOD_CTRL : 0));
}

VTermKey vt(Key k)
{
    static constexpr VTermKey keys[] =
    {
        VTERM_KEY_ENTER, VTERM_KEY_TAB, VTERM_KEY_BACKSPACE, VTERM_KEY_ESCAPE, VTERM_KEY_UP, VTERM_KEY_DOWN,
        VTERM_KEY_LEFT, VTERM_KEY_RIGHT, VTERM_KEY_INS, VTERM_KEY_DEL, VTERM_KEY_HOME, VTERM_KEY_END, VTERM_KEY_PAGEUP,
        VTERM_KEY_PAGEDOWN
    };

    return k < Key::F1 ? keys[int(k)] : VTermKey(VTERM_KEY_FUNCTION_0 + 1 + int(k) - int(Key::F1));
}

// Characters that are not themselves seen but change how others are: a title made of them could look like another one.
bool shown(char32_t c)
{
    const bool control = c < 0x20 || (c >= 0x7f && c < 0xa0);
    const bool format = (c >= 0x200b && c <= 0x200f) || (c >= 0x2028 && c <= 0x202e) || (c >= 0x2060 && c <= 0x206f) ||
                        c == 0xfeff || c == 0x061c;

    return !control && !format;
}

bool blank(const VTermScreenCell& c)
{
    return c.chars[0] == 0 && VTERM_COLOR_IS_DEFAULT_BG(&c.bg) && !c.attrs.reverse;
}

} // namespace

void Screen::append(std::string* out, char32_t c)
{
    if (c < 0x80)
    {
        out->push_back(char(c));
        return;
    }

    if (c < 0x800)
    {
        out->push_back(char(0xc0 | (c >> 6)));
    }
    else if (c < 0x10000)
    {
        out->push_back(char(0xe0 | (c >> 12)));
        out->push_back(char(0x80 | ((c >> 6) & 0x3f)));
    }
    else
    {
        out->push_back(char(0xf0 | (c >> 18)));
        out->push_back(char(0x80 | ((c >> 12) & 0x3f)));
        out->push_back(char(0x80 | ((c >> 6) & 0x3f)));
    }

    out->push_back(char(0x80 | (c & 0x3f)));
}

// `s` must be valid UTF-8.
std::u32string Screen::characters(std::string_view s)
{
    std::u32string out;

    for (std::size_t i = 0; i < s.size();)
    {
        const auto b = (unsigned char)(s[i]);
        const std::size_t n = b < 0x80 ? 1 : b < 0xe0 ? 2 : b < 0xf0 ? 3 : 4;
        char32_t c = n == 1 ? b : b & (0xff >> (n + 1));

        for (std::size_t k = 1; k < n && i + k < s.size(); ++k)
        {
            c = (c << 6) | ((unsigned char)(s[i + k]) & 0x3f);
        }

        out.push_back(c);
        i += n;
    }

    return out;
}

class Screen::Impl
{
public:
    using Line = std::vector<VTermScreenCell>;

    Impl(int cols, int rows)
        : vterm(vterm_new(rows, cols)),
          screen(vterm_obtain_screen(vterm))
    {
        static const VTermScreenCallbacks callbacks =
        {
            nullptr, nullptr, &Impl::cursor, &Impl::property, nullptr, nullptr, &Impl::push, &Impl::pop, &Impl::clear
        };

        vterm_set_utf8(vterm, 1);

        const auto answerTerminal = [](const char* s, std::size_t n, void* self)
        {
            static_cast<Impl*>(self)->answer({ s, n });
        };

        vterm_output_set_callback(vterm, answerTerminal, this);
        vterm_screen_set_callbacks(screen, &callbacks, this);
        vterm_screen_enable_altscreen(screen, 1);
        setColours();
        vterm_screen_reset(screen, 1);
    }

    ~Impl() { vterm_free(vterm); }

    // The sixteen that programs call by number, made to be read on the terminal's dark background: libvterm's own blue
    // is not.
    void setColours()
    {
        static constexpr std::uint8_t table[16][3] =
        {
            { 0x4b, 0x55, 0x63 },
            { 0xf0, 0x71, 0x78 },
            { 0x5f, 0xc9, 0x7a },
            { 0xe0, 0xb3, 0x4c },
            { 0x6c, 0xa8, 0xff },
            { 0xcf, 0x8e, 0xf0 },
            { 0x4f, 0xc3, 0xd0 },
            { 0xd6, 0xdc, 0xe3 },
            { 0x8a, 0x96, 0xa5 },
            { 0xff, 0x92, 0x98 },
            { 0x86, 0xe0, 0x9b },
            { 0xf5, 0xcf, 0x73 },
            { 0x94, 0xc1, 0xff },
            { 0xe0, 0xb0, 0xfa },
            { 0x7e, 0xdd, 0xe6 },
            { 0xff, 0xff, 0xff }
        };

        VTermState* state = vterm_obtain_state(vterm);
        for (int i = 0; i < 16; ++i)
        {
            VTermColor color;

            vterm_color_rgb(&color, table[i][0], table[i][1], table[i][2]);
            vterm_state_set_palette_color(state, i, &color);
        }
    }

    void answer(std::string_view s)
    {
        if (out.size() + s.size() <= kMaxReplies)
        {
            out += s;
        }
    }

    std::string take(std::string before) // what was added since, and what was waiting stays
    {
        std::string made = std::exchange(out, {});

        out = std::move(before);
        return made;
    }

    static int cursor(VTermPos pos, VTermPos, int, void* self)
    {
        static_cast<Impl*>(self)->at = pos;
        return 1;
    }

    static int property(VTermProp p, VTermValue* v, void* self)
    {
        auto* me = static_cast<Impl*>(self);
        if (p == VTERM_PROP_CURSORVISIBLE)
        {
            me->cursorShown = v->boolean;
        }
        else if (p == VTERM_PROP_ALTSCREEN)
        {
            me->alternate = v->boolean;
        }
        else if (p == VTERM_PROP_MOUSE)
        {
            me->mouse = v->number;
        }

        return 1;
    }

    void setTitle(const std::string& raw)
    {
        title.clear();

        std::size_t n = 0;
        for (const char32_t c : characters(base::Text::sanitizeUtf8(raw)))
        {
            if (shown(c) && n++ < kMaxTitle)
            {
                append(&title, c);
            }
        }
    }

    static int push(int cols, const VTermScreenCell* cells, void* self)
    {
        auto* me = static_cast<Impl*>(self);

        while (cols > 0 && blank(cells[cols - 1]))
        {
            --cols;
        }

        me->history.emplace_back(cells, cells + cols);
        me->cells += std::size_t(cols);

        while (me->history.size() > kHistoryLines || me->cells > kHistoryCells)
        {
            me->cells -= me->history.front().size();
            me->history.pop_front();
            ++me->forgotten;
        }

        return 1;
    }

    static int pop(int cols, VTermScreenCell* cells, void* self)
    {
        auto* me = static_cast<Impl*>(self);

        if (me->history.empty())
        {
            return 0;
        }

        const Line line = std::move(me->history.back());

        me->history.pop_back();
        me->cells -= line.size();

        for (int i = 0; i < cols; ++i)
        {
            cells[i] = std::size_t(i) < line.size() ? line[std::size_t(i)] : me->empty();
        }

        // a wide character needs both of its cells
        if (cols > 0 && cells[cols - 1].width > 1)
        {
            cells[cols - 1] = me->empty();
        }

        return 1;
    }

    static int clear(void* self)
    {
        auto* me = static_cast<Impl*>(self);
        me->forgotten += std::int64_t(me->history.size());

        me->history.clear();
        me->cells = 0;
        return 1;
    }

    VTermScreenCell empty() const
    {
        VTermScreenCell cell{};
        cell.width = 1;

        vterm_state_get_default_colors(vterm_obtain_state(vterm), &cell.fg, &cell.bg);
        return cell;
    }

    // libvterm keeps margins and the saved cursor over a resize even where the new size does not have them, and then
    // reads and writes past its lines, or aborts. So the margins go first, as in other terminals, and both cursors move
    // inside.
    void bringInside(int rows, int cols)
    {
        VTermPos now{ 0, 0 };

        const auto feed = [this](const std::string& s)
        {
            vterm_input_write(vterm, s.data(), s.size());
        };

        const auto place = [&](VTermPos p)
        {
            feed("\x1b[" + std::to_string(std::clamp(p.row, 0, std::min(rows, kMaxRows) - 1) + 1) + ";" +
                 std::to_string(std::clamp(p.col, 0, cols - 1) + 1) + "H");
        };

        VTermState* state = vterm_obtain_state(vterm);

        vterm_state_get_cursorpos(state, &now);

        const std::string kept = out; // none of this may answer the program
        const bool visible = cursorShown;

        feed("\x1b[?6l\x1b[?69l\x1b[r\x1b"
             "8");

        VTermPos saved{ 0, 0 };

        vterm_state_get_cursorpos(state, &saved);
        feed("\x1b[?6l");
        place(saved);
        feed("\x1b"
             "7\x1b[0m");
        feed(visible ? "\x1b[?25h" : "\x1b[?25l");
        place({ std::min(now.row, this->rows() - 1), now.col });
        out = kept;
    }

    int rows() const
    {
        int r = 0;
        int c = 0;

        vterm_get_size(vterm, &r, &c);
        return r;
    }

    bool raw(std::int64_t line, int col, VTermScreenCell* c) const
    {
        const std::int64_t i = line - forgotten;
        const std::int64_t row = i - std::int64_t(history.size());

        if (i < 0 || col < 0)
        {
            return false;
        }

        if (row >= 0)
        {
            return row < kMaxRows && vterm_screen_get_cell(screen, { int(row), col }, c) != 0;
        }

        const Line& one = history[std::size_t(i)];

        if (std::size_t(col) >= one.size())
        {
            return false;
        }

        *c = one[std::size_t(col)];

        return true;
    }

    Colour colour(VTermColor c) const
    {
        if (VTERM_COLOR_IS_DEFAULT_FG(&c) || VTERM_COLOR_IS_DEFAULT_BG(&c))
        {
            return {};
        }

        vterm_screen_convert_color_to_rgb(screen, &c);
        return { c.rgb.red, c.rgb.green, c.rgb.blue, false };
    }

    VTerm* vterm;
    VTermScreen* screen;
    std::deque<Line> history;
    std::size_t cells = 0;
    std::int64_t forgotten = 0;
    std::string out;
    std::string title;
    Guard guard;
    VTermPos at{ 0, 0 };
    bool cursorShown = true;
    bool alternate = false;
    int mouse = VTERM_PROP_MOUSE_NONE;
};

Screen::Screen(int cols, int rows)
    : m(std::make_unique<Impl>(std::clamp(cols, kMinCols, kMaxCols), std::clamp(rows, kMinRows, kMaxRows)))
{}

Screen::~Screen() = default;

void Screen::write(std::string_view output)
{
    const std::string safe = m->guard.pass(output, cols());

    vterm_input_write(m->vterm, safe.data(), safe.size());

    if (std::string text; m->guard.takeTitle(&text))
    {
        m->setTitle(text);
    }

    vterm_screen_flush_damage(m->screen);
}

void Screen::resize(int cols, int rows)
{
    cols = std::clamp(cols, kMinCols, kMaxCols);
    rows = std::clamp(rows, kMinRows, kMaxRows);

    if (cols == this->cols() && rows == this->rows())
    {
        return;
    }

    m->bringInside(rows, cols);
    vterm_set_size(m->vterm, rows, cols);
    vterm_state_get_cursorpos(vterm_obtain_state(m->vterm), &m->at);
}

int Screen::cols() const
{
    int r = 0;
    int c = 0;

    vterm_get_size(m->vterm, &r, &c);
    return c;
}

int Screen::rows() const
{
    int r = 0;
    int c = 0;

    vterm_get_size(m->vterm, &r, &c);
    return r;
}

std::int64_t Screen::firstLine() const
{
    return m->forgotten;
}

std::int64_t Screen::screenLine() const
{
    return m->forgotten + std::int64_t(m->history.size());
}

std::int64_t Screen::cursorLine() const
{
    return screenLine() + m->at.row;
}

int Screen::cursorCol() const
{
    return m->at.col;
}

bool Screen::cursorVisible() const
{
    return m->cursorShown;
}

bool Screen::alternate() const
{
    return m->alternate;
}

bool Screen::wantsMouse() const
{
    return m->mouse != VTERM_PROP_MOUSE_NONE;
}

const std::string& Screen::title() const
{
    return m->title;
}

Cell Screen::cell(std::int64_t line, int col) const
{
    VTermScreenCell cell;
    Cell out;

    if (!m->raw(line, col, &cell))
    {
        return out;
    }

    for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && cell.chars[i] != 0 && cell.chars[i] != std::uint32_t(-1); ++i)
    {
        out.text.push_back(char32_t(cell.chars[i]));
    }

    out.width = std::max(1, int(cell.width));
    out.bold = cell.attrs.bold;
    out.italic = cell.attrs.italic;
    out.underline = cell.attrs.underline != 0;
    out.strike = cell.attrs.strike;
    out.reverse = cell.attrs.reverse;
    out.hidden = cell.attrs.conceal;
    out.foreground = m->colour(cell.fg);
    out.background = m->colour(cell.bg);
    return out;
}

std::string Screen::text(std::int64_t line, int fromCol, int toCol) const
{
    std::string text;
    std::size_t end = 0;

    for (int col = std::max(0, fromCol); col < std::min(toCol, cols()); ++col)
    {
        const Cell currentCell = cell(line, col);

        if (currentCell.text.empty() && col > 0 && cell(line, col - 1).width > 1)
        {
            continue;
        }

        if (currentCell.text.empty())
        {
            text += ' ';
        }

        for (const char32_t ch : currentCell.text)
        {
            append(&text, ch);
        }

        if (!currentCell.text.empty() && currentCell.text != U" ")
        {
            end = text.size();
        }
    }

    return text.substr(0, end);
}

// Shells read the plain forms of these four, not the ones libvterm has for each modifier.
std::string Screen::key(Key k, Modifiers mods)
{
    if (k == Key::Enter || k == Key::Backspace || k == Key::Escape)
    {
        mods = { false, mods.alt, false };
    }

    if (k == Key::Tab)
    {
        mods = { mods.shift, false, false };
    }

    std::string before = std::exchange(m->out, {});

    vterm_keyboard_key(m->vterm, vt(k), vt(mods));
    return m->take(std::move(before));
}

std::string Screen::typed(std::string_view text, Modifiers mods)
{
    std::string clean = base::Text::sanitizeUtf8(text);

    if (clean.empty())
    {
        return clean;
    }

    if (mods.ctrl)
    {
        const char c = clean[0];
        if (c == '?')
        {
            clean = "\x7f";
        }
        else if (c == ' ')
        {
            clean = std::string(1, '\0');
        }
        else if (c >= '@' && c <= '~')
        {
            clean = std::string(1, char(c & 0x1f));
        }
    }

    return mods.alt ? "\x1b" + clean : clean;
}

std::string Screen::pasted(std::string_view text)
{
    std::string clean;

    char32_t last = 0;
    for (const char32_t c : characters(base::Text::sanitizeUtf8(text)))
    {
        const bool end = c == U'\n' || c == U'\r';
        if (end && !(c == U'\n' && last == U'\r'))
        {
            clean += '\r';
        }

        if (c == U'\t' || (c >= 0x20 && c != 0x7f && !(c >= 0x80 && c < 0xa0)))
        {
            append(&clean, c);
        }

        last = c;
    }

    std::string before = std::exchange(m->out, {});

    vterm_keyboard_start_paste(m->vterm);
    m->out += clean;
    vterm_keyboard_end_paste(m->vterm);
    return m->take(std::move(before));
}

std::string Screen::mouse(int row, int col, int button, bool down, Modifiers mods)
{
    std::string before = std::exchange(m->out, {});

    vterm_mouse_move(m->vterm, std::clamp(row, 0, rows() - 1), std::clamp(col, 0, cols() - 1), vt(mods));

    if (button > 0)
    {
        vterm_mouse_button(m->vterm, button, down, vt(mods));
    }

    return m->take(std::move(before));
}

std::string Screen::takeReplies()
{
    return std::exchange(m->out, {});
}

} // namespace updraft::terminal_screen
