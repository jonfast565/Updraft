#include "SettingsWindow.h"

#include "Controls.h"
#include "Ink.h"
#include "MacFile.h"
#include "Hfs.h"
#include "MacSystem.h"
#include "Question.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/OwnFile.h"

#include <AppleEvents.h>
#include <LowMem.h>
#include <Menus.h>
#include <StandardFile.h>
#include <algorithm>

namespace updraft::macos9
{

using namespace platinum;
using legacy::Contents;
using legacy::Files;
using legacy::OwnFile;
using Control = legacy::SettingsBook::Control;

namespace
{

constexpr Rect kWindowAt = { 0, 0, 340, 540 };
constexpr Rect kViewsAt = { 12, 14, 32, 254 };
constexpr Rect kWhereAt = { 14, 14, 30, 526 };
constexpr Rect kListAt = { 40, 14, 220, 526 };
constexpr Rect kLabelAt = { 230, 14, 246, 214 };
constexpr Rect kFieldAt = { 227, 218, 247, 374 };
constexpr Rect kCheckAt = kFieldAt;
constexpr Rect kSaidAt = { 254, 14, 300, 374 };
constexpr Rect kDetailAt = { 224, 0, 340, 540 };
constexpr short kButtonsLeft = 386;
constexpr short kButtonsTop = 227;
constexpr short kButtonStep = 25;
constexpr short kButtonHeight = 20;
constexpr Rect kFootAt[] =
{
    {
        310,
        14,
        330,
        124
    },
    {
        310,
        274,
        330,
        348
    },
    {
        310,
        362,
        330,
        436
    },
    {
        310,
        450,
        330,
        524
    }
}; // join, discard, close, save
constexpr char kReturn = 0x0d;
constexpr char kEnter = 0x03;
constexpr char kEscape = 0x1b;
constexpr char kTab = 0x09;

WindowPtr newWindow(ControlHandle* root)
{
    const short kind = MacSystem::before7() ? short(noGrowDocProc) : short(movableDBoxProc);
    Rect at = kWindowAt;
    const Rect screen = qd.screenBits.bounds;
    OffsetRect(&at, short((screen.right - at.right) / 2), short(std::max(48, (screen.bottom - at.bottom) / 3)));
    const WindowPtr window = MacSystem::color()
                                 ? NewCWindow(nullptr, &at, "\pSettings", false, kind, WindowPtr(-1), false, 0)
                                 : NewWindow(nullptr, &at, "\pSettings", false, kind, WindowPtr(-1), false, 0);
    SetThemeWindowBackground(window, kDialogBackground, false);
    CreateRootControl(window, root);
    SetPort(window);
    return window;
}

} // namespace

std::string SettingsWindow::dots(const std::string& s)
{
    return base::Text::replaceAll(s, "...", "\xC9");
}

SettingsWindow::SettingsWindow(legacy::Cli& cli, legacy::Host& host, const std::string& folder)
    : m_cli(cli),
      m_host(host),
      m_folder(folder),
      m_window(newWindow(&m_root)),
      m_where(Controls::add(m_window, { kStaticText }, kWhereAt, "", nullptr)),
      m_label(Controls::add(m_window, { kStaticText }, kLabelAt, "", nullptr)),
      m_check(Controls::add(m_window, { kCheckBox }, kCheckAt, "On", nullptr)),
      m_said(Controls::add(m_window, { kStaticText, 0, 1, true }, kSaidAt, "", nullptr)),
      m_list(m_window, nullptr),
      m_line(m_window, kFieldAt)
{
    for (short i = 0; i < Book::kMostButtons; ++i)
    {
        const short top = short(kButtonsTop + i * kButtonStep);
        m_buttons[i].control = Controls::add(m_window, { kPushButton },
                                             { top, kButtonsLeft, short(top + kButtonHeight), 526 }, "", nullptr);
    }

    for (int i = 0; i < 4; ++i)
    {
        m_foot[i].control = Controls::add(m_window, { kPushButton }, kFootAt[i], "", nullptr);
    }

    Controls::ring(m_foot[3].control, true);
    m_list.place(kListAt);
    m_book.read(OwnFile::view(host, folder).dump());
    show();
    ShowWindow(m_window);
}

SettingsWindow::~SettingsWindow()
{
    forget(m_window);
    DisposeWindow(m_window);
}

void SettingsWindow::run(legacy::Cli& cli, legacy::Host& host, const std::string& folder, const Others& others)
{
    SettingsWindow window(cli, host, folder);
    window.loop(others);
}

void SettingsWindow::loop(const Others& others)
{
    constexpr long kBlink = 15;
    while (!m_done)
    {
        EventRecord event;
        const bool any = WaitNextEvent(everyEvent, &event, kBlink, nullptr);
        SetPort(m_window);

        if (any)
        {
            handle(event, others);
        }
        else
        {
            m_line.idle();
        }
    }
}

void SettingsWindow::handle(EventRecord& e, const Others& others)
{
    constexpr unsigned long kSuspendOrResume = 1;
    constexpr unsigned long kResume = 1;
    switch (e.what)
    {
    case mouseDown:
        return mouse(e);
    case keyDown:
    case autoKey:
        return key(e);
    case updateEvt:
        return WindowPtr(e.message) == m_window ? draw() : others(e);
    case kHighLevelEvent:
        AEProcessAppleEvent(&e);
        return;
    case activateEvt:
        if (WindowPtr(e.message) != m_window)
        {
            return others(e);
        }

        m_active = e.modifiers & activeFlag;
        return redraw(kWindowAt);
    case osEvt:
        if (e.message >> 24 == kSuspendOrResume)
        {
            m_active = e.message & kResume;
        }

        return redraw(kWindowAt);
    default:
        return;
    }
}

void SettingsWindow::mouse(EventRecord& e)
{
    WindowPtr at = nullptr;
    const short part = FindWindow(e.where, &at);

    if (part == inSysWindow)
    {
        return SystemClick(&e, at);
    }

    if (at != m_window)
    {
        return SysBeep(1);
    }

    if (part == inDrag)
    {
        return DragWindow(at, e.where, &qd.screenBits.bounds);
    }

    if (part != inContent)
    {
        return;
    }

    Point here = e.where;
    GlobalToLocal(&here);
    click(here, short(e.modifiers));
}

void SettingsWindow::click(Point at, short modifiers)
{
    if (m_list.holds(at))
    {
        m_line.focus(false);
        m_list.click(at);
        const bool twice =
            TickCount() - m_clicked < (unsigned long)(LMGetDoubleTime()) && m_clickedRow == m_list.chosen();
        m_clicked = twice ? 0 : TickCount();
        m_clickedRow = m_list.chosen();
        return twice ? openOrTick() : choose(m_list.chosen());
    }

    if (m_book.first() && PtInRect(at, &kViewsAt))
    {
        const int view = popUp(kViewsAt, m_book.views(), m_book.view());
        if (view >= 0)
        {
            m_book.setView(view);
        }

        return show();
    }

    if (m_field.control == Control::Choice && m_field.can && PtInRect(at, &kFieldAt))
    {
        const int choice = popUp(kFieldAt, m_field.choices, m_field.choice);
        if (choice >= 0)
        {
            m_book.pick(choice);
        }

        return show();
    }

    if (m_field.can && m_line.holds(at))
    {
        return m_line.click(at, modifiers & shiftKey);
    }

    short part = 0;
    const ControlHandle control = FindControlUnderMouse(at, m_window, &part);

    if (!control)
    {
        return;
    }

    if (m_list.owns(control))
    {
        return m_list.scroll(at, modifiers);
    }

    if (!HandleControlClick(control, at, modifiers, nullptr))
    {
        return;
    }

    if (control == m_check)
    {
        return m_book.check(!m_field.on), show();
    }

    for (const Button& b : m_buttons)
    {
        if (b.control == control && b.can)
        {
            return press(b.what);
        }
    }

    for (const Button& b : m_foot)
    {
        if (b.control == control && b.can)
        {
            return press(b.what);
        }
    }
}

// Tab goes between the list and the line; Return and Escape press the buttons they press everywhere.
void SettingsWindow::key(const EventRecord& e)
{
    const char c = char(e.message & charCodeMask);

    if (e.modifiers & cmdKey)
    {
        return c == '.' ? leave() : m_line.focused() ? (m_line.command(c), typed()) : void();
    }

    if (c == kReturn || c == kEnter)
    {
        return enter();
    }

    if (c == kEscape)
    {
        return leave();
    }

    if (c == kTab)
    {
        return m_line.focus(!m_line.focused() && m_field.can);
    }

    if (!m_line.focused())
    {
        return keyInList(c);
    }

    m_line.key(c);
    typed();
}

void SettingsWindow::keyInList(char c)
{
    const int now = m_book.chosen();

    if (c == ' ')
    {
        return openOrTick();
    }

    if (c == 0x1e)
    {
        return choose(now - 1);
    }

    if (c == 0x1f)
    {
        return choose(now + 1);
    }

    if (c == 0x0b)
    {
        return choose(now - m_list.page());
    }

    if (c == 0x0c)
    {
        choose(now + m_list.page());
    }
}

void SettingsWindow::choose(int row)
{
    m_book.choose(row);
    show();
}

void SettingsWindow::typed()
{
    if (m_line.text() == m_field.text)
    {
        return;
    }

    m_book.type(m_line.text());
    m_field = m_book.field();
    showButtons();
    redraw(kDetailAt);
    redraw(kListAt);
}

void SettingsWindow::openOrTick()
{
    if (m_field.control == Control::Check && m_field.can)
    {
        return m_book.check(!m_field.on), show();
    }

    if (m_field.control == Control::Nothing)
    {
        return press(Do::Open);
    }

    if (m_field.control == Control::Text && m_field.can)
    {
        m_line.focus(true);
    }
}

void SettingsWindow::enter()
{
    for (const Button& b : m_buttons)
    {
        if (b.there && b.what == Do::Add && b.can && m_line.focused())
        {
            return press(Do::Add); // the name just typed
        }
    }

    if (!m_foot[3].can)
    {
        return SysBeep(1);
    }

    Controls::press(m_foot[3].control);
    press(m_foot[3].what);
}

void SettingsWindow::leave()
{
    if (!m_book.first())
    {
        return m_book.press(m_book.foot().back().what), show(); // Cancel, or Done where there is only that
    }

    const int n = m_book.waiting();
    m_done = n == 0 ||
             confirm("Discard the changes?",
                     n == 1 ? "One change is not saved." : std::to_string(n) + " changes are not saved.", "Discard");
}

void SettingsWindow::press(Do what)
{
    if (what == Do::Save)
    {
        return save("settings", m_book.changes());
    }

    if (what == Do::Join)
    {
        return join();
    }

    if (what == Do::Choose)
    {
        return folderOfProgram();
    }

    if (what == Do::Cancel)
    {
        return leave();
    }

    m_book.press(what);
    show();
}

int SettingsWindow::popUp(const Rect& at, const std::vector<std::string>& names, int chosen) const
{
    const MenuHandle menu = GetMenuHandle(kChoices);
    Controls::list(menu, names, chosen);

    Point corner =
    {
        at.top,
        at.left
    };

    LocalToGlobal(&corner);
    const long choice = PopUpMenuSelect(menu, corner.v, corner.h, short(std::max(0, chosen) + 1));
    return (choice >> 16) == kChoices ? int(choice & 0xffff) - 1 : -1;
}

bool SettingsWindow::confirm(const std::string& title, const std::string& text, const std::string& button) const
{
    std::string none;
    const auto body = []
    {
        return base::Time::now();
    };

    return Question::ask(Contents::Action::Check, { title, text, button, {} }, body, &none);
}

// The older dialog, which every system here has.
bool SettingsWindow::pickFile(OSType type, std::string* path)
{
    SFReply reply = {};
    SFTypeList types = { type, 0, 0, 0 };

    const Point at =
    {
        80,
        90
    };

    SFGetFile(at, "\p", nullptr, type ? 1 : -1, types, nullptr, &reply);
    FSSpec file;

    if (!reply.good || Hfs::spec(reply.vRefNum, 0, reply.fName, &file) != noErr)
    {
        return false;
    }

    *path = MacFile::pathOf(file);
    return !path->empty();
}

void SettingsWindow::folderOfProgram()
{
    std::string program;
    if (pickFile('APPL', &program))
    {
        m_book.type(program.substr(0, program.rfind(':')));
    }

    show();
}

void SettingsWindow::join()
{
    std::string path;
    std::string why;

    if (!pickFile(0, &path))
    {
        return redraw(kWindowAt);
    }

    const std::string file = Files::read(m_host, path, legacy::Config::kMaxBytes, &why).value_or("");
    const auto joining = m_book.joining(file);

    if (joining.problem.empty() && confirm("Join a Fleet", joining.question, "Join"))
    {
        return save("join", file);
    }

    if (!joining.problem.empty())
    {
        Question::tell("Join a Fleet", joining.problem, 3600);
    }

    redraw(kWindowAt);
}

void SettingsWindow::save(const char* verb, const std::string& text)
{
    std::string why;
    const std::string file = m_host.paths().join(m_folder, OwnFile::kChanges);
    m_book.busy(true);
    show();
    SetCursor(*GetCursor(watchCursor));

    if (Files::writePrivate(m_host, file, text, &why))
    {
        m_book.ended(m_cli.run({ verb, file, base::Crypto::sha256Hex(text) }), m_cli.view().ini());
    }
    else
    {
        m_book.failed(why);
    }

    m_host.remove(file);
    m_book.read(OwnFile::view(m_host, m_folder).dump());
    InitCursor();
    show();
}

void SettingsWindow::show()
{
    static const std::vector<Contents::Column> kFirst =
    {
        {
            "Setting",
            48
        },
        {
            "Value",
            32
        },
        {
            "From",
            20
        }
    };

    static const std::vector<Contents::Column> kInside =
    {
        {
            "Setting",
            42
        },
        {
            "Value",
            58
        }
    };

    const bool first = m_book.first();
    std::vector<Contents::Row> rows;

    for (const Book::Line& l : m_book.lines())
    {
        rows.push_back(first ? Contents::Row{ l.name, l.value, l.from } : Contents::Row{ l.name, l.value });
    }

    const bool same = int(rows.size()) == m_rows && m_title == m_book.title();
    m_rows = int(rows.size());
    m_title = m_book.title();
    same ? m_list.change(std::move(rows), m_book.chosen())
         : m_list.fill(first ? kFirst : kInside, std::move(rows), m_book.chosen(), true);
    Controls::text(m_where, m_title);
    SetControlVisibility(m_where, !first, false);
    m_field = m_book.field();
    const bool check = m_field.control == Control::Check;
    const bool line = m_field.control == Control::Text;
    Controls::text(m_label, m_field.label);
    SetControlValue(m_check, m_field.on);
    SetControlVisibility(m_check, check, false);
    Controls::enable(m_check, m_field.can);
    m_line.show(line, m_field.secret);

    if (line)
    {
        m_line.set(m_field.text);
    }

    if (!m_field.can)
    {
        m_line.focus(false);
    }

    showButtons();
    redraw(kWindowAt);
}

void SettingsWindow::showButtons()
{
    const auto set = [](Button& to, const Book::Button* b)
    {
        to.there = b != nullptr;
        to.can = b && b->can;

        if (b)
        {
            to.what = b->what;
        }

        if (b)
        {
            Controls::title(to.control, dots(b->title));
        }

        SetControlVisibility(to.control, to.there, false);
        Controls::enable(to.control, to.can);
    };

    const auto all = m_book.buttons();
    const auto foot = m_book.foot();

    for (std::size_t i = 0; i < std::size_t(Book::kMostButtons); ++i)
    {
        set(m_buttons[i], i < all.size() ? &all[i] : nullptr);
    }

    const auto of = [&foot](Do what)
    {
        for (const auto& b : foot)
        {
            if (b.what == what)
            {
                return &b;
            }
        }

        return static_cast<const Book::Button*>(nullptr);
    };

    const Book::Button close
    {
        Do::Cancel,
        "Close",
        true
    };

    set(m_foot[0], of(Do::Join));
    set(m_foot[1], of(Do::Discard));
    set(m_foot[2], m_book.first() ? &close : of(Do::Cancel));
    set(m_foot[3], m_book.first() ? of(Do::Save) : of(Do::Done));
    Controls::text(m_said, m_book.about());

    if (!m_book.first())
    {
        return;
    }

    // lines may say something else now
    std::vector<Contents::Row> rows;

    for (const Book::Line& l : m_book.lines())
    {
        rows.push_back({ l.name, l.value, l.from });
    }

    if (int(rows.size()) == m_rows)
    {
        m_list.change(std::move(rows), m_book.chosen());
    }
}

void SettingsWindow::redraw(const Rect& part)
{
    SetPort(m_window);
    InvalRect(&part);
    draw();
}

void SettingsWindow::draw()
{
    SetPort(m_window);
    BeginUpdate(m_window);
    EraseRect(&m_window->portRect);
    UpdateControls(m_window, m_window->visRgn);
    drawOver();
    SetPort(m_window);

    if (m_book.first())
    {
        const auto views = m_book.views();
        drawPopUp(kViewsAt, views[std::size_t(m_book.view())], true);
    }

    m_list.draw(m_active);

    if (m_field.control == Control::Choice)
    {
        drawPopUp(kFieldAt, m_field.choice < 0 ? std::string() : m_field.choices[std::size_t(m_field.choice)],
                  m_field.can);
    }

    m_line.draw(m_active);
    EndUpdate(m_window);
}

void SettingsWindow::drawPopUp(const Rect& at, const std::string& text, bool can) const
{
    constexpr int kArrow = 24;

    const ButtonLook look =
    {
        m_active && can ? kActive : kInactive,
        0,
        0
    };

    DrawThemeButton(&at, kPopUpButton, &look, nullptr, nullptr, nullptr, 0);
    Ink::text(text, at.left + 8, at.bottom - 6, at.right - at.left - 8 - kArrow);
}

} // namespace updraft::macos9
