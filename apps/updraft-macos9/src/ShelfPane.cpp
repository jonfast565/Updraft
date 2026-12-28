#include "ShelfPane.h"

#include "Controls.h"
#include "Ink.h"
#include "Question.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/Files.h"
#include "updraft/model/SoftwareIcon.h"

namespace updraft::macos9
{

using namespace platinum;
using legacy::Contents;
using legacy::Shelf;

namespace
{

constexpr auto kTab = Contents::Tab::Software;
constexpr Rect kWhatAt = { 52, 28, 68, 372 };
constexpr Rect kFindAt = { 48, 384, 68, 474 };
constexpr Rect kViewAt = { 48, 482, 68, 572 };
constexpr Rect kListAt = { 76, 28, 252, 572 };
constexpr Rect kGroupAt = { 258, 28, 346, 572 };
constexpr Rect kTextAt = { 280, 42, 340, 448 };
constexpr Rect kFirstAt = { 280, 462, 300, 558 };
constexpr Rect kRemoveAt = { 312, 462, 332, 558 };
constexpr Rect kAll = { 44, 24, 350, 576 };
constexpr unsigned long kPause = 60; // ticks after which typing starts a new name
constexpr const char* kEllipsis = "\xC9";

enum : char
{
    kUp = 0x1e,
    kDown = 0x1f,
    kLeft = 0x1c,
    kRight = 0x1d,
    kPageUp = 0x0b,
    kPageDown = 0x0c,
    kHome = 0x01,
    kEnd = 0x04,
    kReturn = 0x0d,
    kEnter = 0x03
};

}

ShelfPane::ShelfPane(WindowPtr window, ControlHandle tabs, Contents& contents, legacy::Host& host,
                     const std::string& folder, Redraw redraw)
    : m_contents(contents),
      m_host(host),
      m_settings(host.paths().join(folder, "window.txt")),
      m_redraw(std::move(redraw)),
      m_painter(host, folder),
      m_what(Controls::add(window, { kStaticText, 0, 1, true }, kWhatAt, "", tabs)),
      m_find(Controls::add(window, { kPushButton }, kFindAt, "Find\xC9", tabs)),
      m_view(Controls::add(window, { kPushButton }, kViewAt, "", tabs)),
      m_group(Controls::add(window, { kTitledGroupBox }, kGroupAt, "", tabs)),
      m_text(Controls::add(window, { kStaticText, 0, 1, true }, kTextAt, "", m_group)),
      m_first(Controls::add(window, { kPushButton }, kFirstAt, "", m_group)),
      m_remove(Controls::add(window, { kPushButton }, kRemoveAt, "Remove\xC9", m_group)),
      m_icons(window, tabs,
              [this](int index, Point at)
              {
                  m_painter.draw(m_contents.shelf().at(index), SoftwareIcon::kLarge, at, Ink::kWhite);
              }),
      m_list(window, tabs)
{
    m_icons.place(kListAt);
    m_list.place(kListAt);

    const auto draw = [this](int row, Point at, bool chosen)
    {
        m_painter.draw(m_contents.shelf().at(row), SoftwareIcon::kSmall, at, Ink::paper(chosen));
    };

    m_list.pictures(draw);

    std::string why;
    const auto view =
        legacy::Files::exists(m_host, m_settings) ? legacy::Files::read(m_host, m_settings, 16, &why) : std::nullopt;

    m_contents.shelf().icons(!view || base::Text::trimmed(*view) != "list");
    show(false);
}

void ShelfPane::show(bool visible)
{
    m_shown = visible;

    for (const ControlHandle c : { m_what, m_find, m_view, m_group })
    {
        SetControlVisibility(c, visible, false);
    }

    m_icons.show(visible && asIcons());
    m_list.show(visible && !asIcons());
    Controls::ring(m_first, visible);
}

void ShelfPane::read()
{
    m_painter.forget();
    fill();
}

void ShelfPane::fill()
{
    const Shelf& shelf = m_contents.shelf();
    if (asIcons())
    {
        std::vector<IconPane::Item> items;

        for (int i = 0; i < shelf.count(); ++i)
        {
            items.push_back({ shelf.at(i).name, shelf.at(i).said() });
        }

        m_icons.fill(std::move(items), shelf.row());
    }
    else
    {
        m_list.fill(Contents::columns(kTab), m_contents.rows(kTab), shelf.row(), true);
    }

    Controls::text(m_what, what(m_contents, kTab));
    Controls::title(m_view, asIcons() ? "As List" : "As Icons");
    showChosen();
}

void ShelfPane::again()
{
    fill();
    show(m_shown);
    m_redraw(kAll);
}

std::string ShelfPane::what(const Contents& contents, Contents::Tab tab)
{
    const std::string& sought = contents.sought(tab);

    return contents.narrowed(tab) + (sought.empty() ? "" : ": \xD2" + sought + "\xD3"); // in the Mac's own quotes
}

void ShelfPane::showChosen()
{
    const Contents::Detail detail = m_contents.detail(kTab);
    const Contents::Button first = m_contents.mainButton(kTab);

    Controls::title(m_group, detail.title);
    Controls::text(m_text, base::Text::replaceAll(detail.text, "\n", "\r"));
    Controls::title(m_first, first.title.empty() ? "Install" : base::Text::replaceAll(first.title, "...", kEllipsis));
    Controls::enable(m_first, !first.title.empty() && m_contents.can(first.action));
    Controls::enable(m_remove, m_contents.can(Action::Remove));
}

void ShelfPane::draw(bool active) const
{
    asIcons() ? m_icons.draw(active) : m_list.draw(active);
}

void ShelfPane::chosen(int row)
{
    if (row == m_contents.shelf().row())
    {
        return;
    }

    m_contents.choose(row);
    showChosen();
    m_redraw(kGroupAt);
}

void ShelfPane::choose(int row)
{
    asIcons() ? m_icons.choose(row) : m_list.choose(row);
    chosen(asIcons() ? m_icons.chosen() : m_list.chosen());
}

std::optional<ShelfPane::Action> ShelfPane::click(Point at, ControlHandle control, short modifiers)
{
    if (asIcons() && m_icons.holds(at))
    {
        return m_icons.click(at), chosen(m_icons.chosen()), std::nullopt;
    }

    if (!asIcons() && m_list.holds(at))
    {
        if (const int column = m_list.heading(at); column >= 0)
        {
            return m_contents.shelf().sort(column), again(), std::nullopt;
        }

        return m_list.click(at), chosen(m_list.chosen()), std::nullopt;
    }

    if (!control)
    {
        return std::nullopt;
    }

    if (m_icons.owns(control))
    {
        return m_icons.scroll(at, modifiers), std::nullopt;
    }

    if (m_list.owns(control))
    {
        return m_list.scroll(at, modifiers), std::nullopt;
    }

    const bool own = control == m_find || control == m_view || control == m_first || control == m_remove;
    if (!own || HandleControlClick(control, at, modifiers, nullptr) != kButtonPart)
    {
        return std::nullopt;
    }

    if (control == m_find)
    {
        return find(), std::nullopt;
    }

    if (control == m_view)
    {
        return icons(!asIcons()), std::nullopt;
    }

    return control == m_remove ? Action::Remove : m_contents.mainButton(kTab).action;
}

// The arrows choose, letters go to a name, and Return presses the button with the ring.
std::optional<ShelfPane::Action> ShelfPane::key(char c)
{
    const auto move = [this](int by)
    {
        asIcons() ? m_icons.move(by) : m_list.move(by);
        chosen(asIcons() ? m_icons.chosen() : m_list.chosen());
        return std::nullopt;
    };

    const int line = asIcons() ? m_icons.columns() : 1;
    const int page = asIcons() ? m_icons.page() : m_list.page();
    switch (c)
    {
    case kUp:
        return move(-line);
    case kDown:
        return move(line);
    case kLeft:
        return move(-1);
    case kRight:
        return move(1);
    case kPageUp:
        return move(-page);
    case kPageDown:
        return move(page);
    case kHome:
        return choose(0), std::nullopt;
    case kEnd:
        return choose(m_contents.shelf().count() - 1), std::nullopt;
    case kReturn:
    case kEnter:
        break;
    default:
        return type(c), std::nullopt;
    }

    const Contents::Button first = m_contents.mainButton(kTab);

    if (first.title.empty() || !m_contents.can(first.action))
    {
        return std::nullopt;
    }

    Controls::press(m_first);
    return first.action;
}

void ShelfPane::type(char c)
{
    if (static_cast<unsigned char>(c) < ' ' || c == 0x7f)
    {
        return;
    }

    if (TickCount() - m_typedAt > kPause)
    {
        m_typed.clear();
    }

    m_typedAt = TickCount();
    m_typed += c;

    if (const int row = m_contents.shelf().starting(m_typed); row >= 0)
    {
        choose(row);
    }
}

void ShelfPane::icons(bool icons)
{
    if (icons == asIcons())
    {
        return;
    }

    m_contents.shelf().icons(icons);

    std::string why; // a disk that takes nothing: then it is not remembered

    m_host.remove(m_settings);
    legacy::Files::write(m_host, m_settings, icons ? "icons" : "list", &why);
    again();
}

void ShelfPane::filter(Shelf::By by, int index)
{
    m_contents.shelf().filter(by, index);
    again();
}

void ShelfPane::showAll()
{
    m_contents.shelf().showAll();
    again();
}

void ShelfPane::find()
{
    std::string answer;

    const Contents::Question question
    {
        "Find Software",
        "Find these words in the name, the publisher, the description or the tags. Nothing: show all.",
        "Find",
        m_contents.shelf().sought(),
        true
    };

    const auto body = []
    {
        return base::TimePoint();
    };

    if (Question::ask(Action::Get, question, body, &answer))
    {
        m_contents.shelf().seek(answer);
    }

    again();
}

} // namespace updraft::macos9
