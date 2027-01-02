#include "MainWindow.h"

#include "Controls.h"
#include "HelpWindow.h"
#include "MacFile.h"
#include "MacSystem.h"
#include "SettingsWindow.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/FileLine.h"
#include "updraft/legacy/Files.h"

#include <Icons.h>
#include <Menus.h>
#include <algorithm>

namespace updraft::macos9
{

using namespace platinum;
using legacy::Contents;
using legacy::View;

namespace
{

constexpr short kWindow = 128;
constexpr Rect kTabsAt = { 12, 12, 356, 588 };
constexpr Rect kWhatAt = { 49, 28, 65, 464 };
constexpr Rect kFindAt = { 45, 476, 65, 572 };
constexpr Rect kListAt = { 70, 28, 196, 572 };
constexpr Rect kLongListAt = { 70, 28, 340, 572 };
constexpr Rect kWholeAt = { 50, 28, 340, 572 };
constexpr Rect kGroupAt = { 204, 28, 344, 572 };
constexpr Rect kIconAt = { 230, 42, 262, 74 };
constexpr Rect kTextAt = { 230, 88, 274, 452 };
constexpr Rect kNotesAt = { 278, 88, 336, 558 };
constexpr Rect kInstallAt = { 230, 462, 250, 558 };
constexpr Rect kShortListAt = { 70, 28, 272, 572 };
constexpr Rect kShortWholeAt = { 50, 28, 272, 572 };
constexpr Rect kAboutAt = { 280, 28, 344, 572 };
constexpr Rect kAboutIconAt = { 302, 42, 334, 74 };
constexpr Rect kSaidAt = { 300, 88, 341, 446 };
constexpr Rect kActAt = { 308, 452, 328, 558 };
// ticks
constexpr unsigned long kLookAgain = 3 * 60;
constexpr unsigned long kFilesAgain = 60;
constexpr unsigned long kLookSoon = 40;
constexpr Rect kStatusAt = { 364, 14, 378, 366 };
constexpr Rect kPlaceAt = { 380, 14, 394, 366 };
constexpr Rect kProgressAt = { 381, 14, 393, 184 };
constexpr Rect kAllAt = { 381, 196, 393, 366 };
constexpr Rect kCheckAt = { 369, 382, 389, 478 };
constexpr Rect kUpdateAt = { 369, 490, 389, 586 };

short iconOf(View::Tone tone) // the system's own: 0 stop, 1 note, 2 caution
{
    return tone == View::Tone::Danger ? 0 : tone == View::Tone::Warning ? 2 : 1;
}

WindowPtr newWindow(ControlHandle* root)
{
    const WindowPtr window = MacSystem::color() ? GetNewCWindow(kWindow, nullptr, WindowPtr(-1))
                                                : GetNewWindow(kWindow, nullptr, WindowPtr(-1));

    SetThemeWindowBackground(window, kDialogBackground, false);
    CreateRootControl(window, root);
    SetPort(window);
    return window;
}

} // namespace

MainWindow::MainWindow(legacy::Cli& cli, legacy::Host& host, const std::string& folder)
    : m_cli(cli),
      m_host(host),
      m_folder(folder),
      m_now(
          [&host]
          {
              return host.now();
          }),
      m_contents(host.listsPrograms()),
      m_window(newWindow(&m_root)),
      m_tabs(Controls::add(m_window, { kLargeTabs, 0, short(Contents::kTabs) }, kTabsAt, "", nullptr)),
      m_what(Controls::add(m_window, { kStaticText, 0, 1, true }, kWhatAt, "", m_tabs)),
      m_find(Controls::add(m_window, { kPushButton }, kFindAt, "Find\xC9", m_tabs)),
      m_group(Controls::add(m_window, { kTitledGroupBox }, kGroupAt, "", m_tabs)),
      m_text(Controls::add(m_window, { kStaticText, 0, 1, true }, kTextAt, "", m_group)),
      m_about(Controls::add(m_window, { kTitledGroupBox }, kAboutAt, "", m_tabs)),
      m_said(Controls::add(m_window, { kStaticText, 0, 1, true }, kSaidAt, "", m_about)),
      m_act(Controls::add(m_window, { kPushButton }, kActAt, "", m_about)),
      m_status(Controls::add(m_window, { kStaticText, 0, 1, true }, kStatusAt, "", nullptr)),
      m_place(Controls::add(m_window, { kStaticText, 0, 1, true }, kPlaceAt, "", nullptr)),
      m_progress(Controls::add(m_window, { kProgressBar }, kProgressAt, "", nullptr)),
      m_all(Controls::add(m_window, { kProgressBar }, kAllAt, "", nullptr)),
      m_buttons
      {
          { Action::UpdateAll, Controls::add(m_window, { kPushButton }, kUpdateAt, "Update Now", nullptr) },
          { Action::Check, Controls::add(m_window, { kPushButton }, kCheckAt, "Check Now", nullptr) },
          { Action::Install, Controls::add(m_window, { kPushButton }, kInstallAt, "Install Now", m_group) }
      },
      m_list(m_window, m_tabs),
      m_notes(m_window, m_group, kNotesAt),
      m_shelf(m_window, m_tabs, m_contents, host, folder,
              [this](const Rect& part)
              {
                  redraw(part);
              }),
      m_watch(host, cli)
{
    for (const ControlHandle bar : { m_progress, m_all })
    {
        SetControlMaximum(bar, 100);
    }

    showProgress();
    addTabs();
    m_contents.show(m_cli.view());
    m_shelf.read();
    openTab(0);
    showState();
    ShowWindow(m_window);
}

void MainWindow::addTabs()
{
    for (short i = 0; i < Contents::kTabs; ++i)
    {
        TabInfo tab = {};

        MacFile::pstring(Contents::name(Tab(i)), tab.name);
        SetControlData(m_tabs, short(i + 1), kTabTag, sizeof tab, &tab);
    }

    SetControlValue(m_tabs, 1);
}

// The list has the whole tab, except below what narrows it down and above what is said about a product.
void MainWindow::openTab(int tab)
{
    m_tab = Tab(tab);
    SetControlValue(m_tabs, short(tab + 1));

    if (isLive())
    {
        look();
    }

    const bool seeks = m_tab != Tab::Software && Contents::canSeek(m_tab); // the shelf has its own
    for (const ControlHandle c : { m_what, m_find })
    {
        SetControlVisibility(c, seeks, false);
    }

    m_list.show(m_tab != Tab::Software);
    m_shelf.show(m_tab == Tab::Software);
    Controls::ring(m_buttons[0].control, m_tab != Tab::Software); // Return does what belongs to the tab
    showList();
    showDetail();
    showState();
    redraw();
}

// Below the list, a product with notes has more room than the short text that the other tabs have there, too.
void MainWindow::arrange()
{
    const bool seeks = Contents::canSeek(m_tab);
    const bool notes = m_tab == Tab::Updates && !isBrief();

    SetControlVisibility(m_group, notes, false);
    SetControlVisibility(m_about, isBrief(), false);

    if (m_tab != Tab::Software)
    {
        m_list.place(notes       ? kListAt
                     : isBrief() ? (seeks ? kShortListAt : kShortWholeAt)
                     : seeks     ? kLongListAt
                                 : kWholeAt);
    }
}

void MainWindow::showList()
{
    arrange();

    if (m_tab == Tab::Software)
    {
        return;
    }

    if (Contents::canSeek(m_tab))
    {
        Controls::text(m_what, ShelfPane::what(m_contents, m_tab));
    }

    const auto rows = m_contents.rows(m_tab);

    if (m_tab == Tab::Programs)
    {
        m_running = rows;
        return m_list.fill(Contents::columns(m_tab), rows, m_contents.running().row(), !rows.empty());
    }

    if (m_tab == Tab::Files)
    {
        m_running = rows;
        return m_list.fill(Contents::columns(m_tab), rows, m_contents.files().row(), !rows.empty());
    }

    const bool choose = m_tab == Tab::Updates ? !m_contents.selected().empty() : m_tab == Tab::History && !rows.empty();

    m_list.fill(Contents::columns(m_tab), rows, !choose ? -1 : m_tab == Tab::Updates ? m_contents.row() : 0, choose);
}

void MainWindow::showDetail()
{
    if (isBrief())
    {
        const Contents::Detail about = m_contents.detail(m_tab);

        Controls::title(m_about, about.title);
        return Controls::text(m_said, about.text);
    }

    const Contents::Detail detail = m_contents.detail();

    Controls::title(m_group, detail.title);
    Controls::text(m_text, detail.text);
    m_notes.show(base::Text::replaceAll(detail.notes, "\n", "\r"));
}

void MainWindow::showState()
{
    Controls::text(m_status, m_contents.status());
    Controls::text(m_place, m_contents.place());
    SetControlVisibility(m_place, !m_contents.isBusy(), false);
    SetControlVisibility(m_progress, m_contents.isBusy(), false);
    SetControlVisibility(m_all, m_contents.isBusy() && m_contents.bars().several(), false);

    for (const Button& b : m_buttons)
    {
        Controls::enable(b.control, m_contents.can(b.action));
    }

    if (isBrief())
    {
        const Contents::Button act = m_contents.mainButton(m_tab);

        Controls::title(m_act, base::Text::replaceAll(act.title, "...", "\xC9"));
        SetControlVisibility(m_act, !act.title.empty(), false);
        Controls::enable(m_act, can(act.action));
    }

    m_shelf.showChosen();
}

void MainWindow::redraw()
{
    redraw(m_window->portRect);
}

void MainWindow::redraw(const Rect& part)
{
    SetPort(m_window);
    InvalRect(&part);
    update(); // now: no event comes while the engine works
}

void MainWindow::update()
{
    SetPort(m_window);
    BeginUpdate(m_window);
    EraseRect(&m_window->portRect);
    UpdateControls(m_window, m_window->visRgn);
    drawOver();
    m_tab == Tab::Software ? m_shelf.draw(m_active) : m_list.draw(m_active);

    if (m_tab == Tab::Updates && !isBrief())
    {
        drawIcon();
        m_notes.draw(m_active);
    }

    if (isBrief())
    {
        drawIcon();
    }

    EndUpdate(m_window);
}

void MainWindow::drawIcon() const
{
    const Rect& at = isBrief() ? kAboutIconAt : kIconAt;
    const short number = iconOf(m_contents.detail(m_tab).tone);

    if (!MacSystem::color() || MacSystem::before7())
    {
        const Handle plain = GetIcon(number);
        if (plain)
        {
            PlotIcon(&at, plain);
        }

        return;
    }

    if (const CIconHandle icon = GetCIcon(number))
    {
        PlotCIcon(&at, icon);
        DisposeCIcon(icon);
    }
}

void MainWindow::activate(bool active)
{
    m_active = active;
    SetThemeWindowBackground(m_window, active ? kDialogBackground : kInactiveDialogBackground, false);
    Controls::enable(m_root, active);
    redraw();
}

void MainWindow::progress(int percent)
{
    if (m_contents.bars().progress(percent))
    {
        showProgress();
    }

    working({});
}

void MainWindow::showProgress()
{
    const Boolean unknown = m_contents.bars().percent() < 0;

    if (unknown != m_unknown)
    {
        SetControlData(m_progress, kWholeControl, kIndeterminateTag, sizeof unknown, &unknown);
    }

    m_unknown = unknown;
    SetControlValue(m_progress, short(std::max(0, m_contents.bars().percent())));
    Controls::text(m_status, m_contents.status());
    redraw(kStatusAt);
    redraw(kProgressAt);
    SetControlValue(m_all, short(m_contents.bars().all()));
    SetControlVisibility(m_all, m_contents.isBusy() && m_contents.bars().several(), false);
    redraw(kAllAt);
}

void MainWindow::working(const std::string& what)
{
    const std::string said = m_contents.status();

    m_contents.bars().working(what);

    if (m_contents.status() != said)
    {
        showProgress();
    }

    GrafPtr before = nullptr;

    GetPort(&before);
    SetPort(m_window);
    IdleControls(m_window); // the progress bar moves
    SetPort(before);
}

void MainWindow::filter(Contents::Filter filter)
{
    m_contents.filter(filter);
    showList();
    redraw();
}

void MainWindow::find()
{
    if (m_tab == Tab::Software || !Contents::canSeek(m_tab))
    {
        return shelf().find();
    }

    const char* where =
        m_tab == Tab::Programs ? "Find these words in the name of a program. Nothing: show all."
        : m_tab == Tab::Files
            ? "Find these words in the name of a file, in who asked, or in the state. Nothing: show all."
        : m_tab == Tab::Updates
            ? "Find these words in the name, the versions, the channel or the state. Nothing: show all."
            : "Find these words in the date, the product, the version, the result or the note. Nothing: show all.";
    std::string answer;
    if (Question::ask(Action::Get,
                      {
                          m_tab == Tab::Programs  ? "Find Programs"
                          : m_tab == Tab::Files   ? "Find Files"
                          : m_tab == Tab::Updates ? "Find Updates"
                                                  : "Find in the History",
                          where, "Find", m_contents.sought(m_tab), true
                      },
                      m_now, &answer))
    {
        m_contents.seek(m_tab, answer);
    }

    showList();
    showDetail();
    showState();
    redraw();
}

void MainWindow::copy() const
{
    std::string text = copied();

    if (text.empty())
    {
        return;
    }

    ZeroScrap();
    PutScrap(long(text.size()), 'TEXT', text.data());
}

void MainWindow::act(Action action)
{
    if (!can(action))
    {
        return;
    }

    if (action == Action::End)
    {
        return endProgram();
    }

    if (action == Action::Stop)
    {
        return stopFiles();
    }

    std::string answer;

    if (const auto question = m_contents.question(action, m_now());
        question && !Question::ask(action, *question, m_now, &answer))
    {
        return redraw();
    }

    const Contents::Task task = m_contents.task(action, answer);

    m_contents.busy(task.saying);
    showState();
    redraw();
    SetCursor(*GetCursor(watchCursor));
    m_cli.run(task.arguments);
    m_watch.checked();
    InitCursor();
    m_contents.busy({});
    m_contents.show(m_cli.view());

    for (const legacy::ProductStatus& p : m_cli.products())
    {
        m_renewed = m_renewed || p.renewed;
    }

    m_shelf.read();
    showList();
    showDetail();
    showState();
    redraw();
}

void MainWindow::look()
{
    if (m_tab == Tab::Files)
    {
        std::string why;

        m_contents.files().read(
            legacy::Files::read(m_host, m_host.paths().join(m_folder, legacy::FileLine::kList), 64 * 1024, &why)
                .value_or(""));
        m_nextLook = TickCount() + kFilesAgain;
        return;
    }

    m_contents.look(m_programs);
    m_nextLook = TickCount() + kLookAgain;
}

void MainWindow::idle()
{
    if (!isLive() || TickCount() < m_nextLook)
    {
        return;
    }

    const Contents::Detail before = m_contents.detail(m_tab);

    look();

    if (m_contents.rows(m_tab) != m_running)
    {
        // or it would flicker
        showList();
        redraw(kShortListAt);
    }

    if (const Contents::Detail now = m_contents.detail(m_tab); now.title == before.title && now.text == before.text)
    {
        return;
    }

    showDetail();
    showState();
    redraw(kAboutAt);
}

void MainWindow::watch()
{
    if (m_renewed || !can(Action::Check))
    {
        return;
    }

    // Whoever clicks or types here doesn't wait for a server: their event stays where it is, and comes next.
    const auto goesOn = []
    {
        EventRecord e;

        return !EventAvail(mDownMask | keyDownMask | highLevelEventMask, &e);
    };

    m_asking = true;

    const bool wants = m_watch.wants(goesOn);

    m_asking = false;

    if (wants)
    {
        act(Action::Check);
    }
}

void MainWindow::endProgram()
{
    const auto question = m_contents.question(Action::End, m_now());
    std::string answer;
    if (!question || !Question::ask(Action::End, *question, m_now, &answer))
    {
        return redraw();
    }

    m_contents.endProgram(m_programs);
    m_nextLook = TickCount() + kLookSoon; // it needs the processor to quit
    showDetail();
    showState();
    redraw();
}

void MainWindow::stopFiles()
{
    std::string why;

    legacy::FileLine::ask(m_host, m_folder, m_contents.files().stop(), &why);
    showList();
    showDetail();
    showState();
    redraw();
}

void MainWindow::askForHelp(int subject)
{
    m_contents.about(subject);
    act(Action::Help);
}

// What happens to this window while another one is open.
void MainWindow::behind(const EventRecord& e)
{
    if (e.what == updateEvt)
    {
        update();
    }

    if (e.what == activateEvt)
    {
        activate(e.modifiers & activeFlag);
    }
}

void MainWindow::help()
{
    const auto prompt = [this](EventRecord& e)
    {
        behind(e);
    };

    HelpWindow::run(legacy::HelpText::of(m_tab), prompt);
}

void MainWindow::settings()
{
    if (m_contents.isBusy())
    {
        return;
    }

    const auto prompt = [this](EventRecord& e)
    {
        behind(e);
    };

    SettingsWindow::run(m_cli, m_host, m_folder, prompt);
    m_watch.checked();
    m_contents.show(m_cli.view()); // saving them checks as well
    m_shelf.read();
    showList();
    showDetail();
    showState();
    redraw();
}

void MainWindow::subjects()
{
    Point at =
    {
        kActAt.top,
        kActAt.left
    };

    LocalToGlobal(&at);

    const long choice = PopUpMenuSelect(GetMenuHandle(kSubjects), at.v, at.h, 1);
    if ((choice >> 16) == kSubjects && (choice & 0xffff) > 0)
    {
        askForHelp(int(choice & 0xffff) - 1);
    }
}

ShelfPane& MainWindow::shelf()
{
    if (m_tab != Tab::Software)
    {
        openTab(int(Tab::Software));
    }

    return m_shelf;
}

void MainWindow::selected(int row)
{
    const int before = m_tab == Tab::Programs ? m_contents.running().row()
                       : m_tab == Tab::Files  ? m_contents.files().row()
                                              : m_contents.row();
    if ((m_tab != Tab::Updates && !isLive()) || row < 0 || row == before)
    {
        return;
    }

    const bool brief = isBrief();

    m_tab == Tab::Programs ? m_contents.running().choose(row)
    : m_tab == Tab::Files  ? m_contents.files().choose(row)
                           : m_contents.select(row);

    if (isBrief() != brief)
    {
        arrange();
    }

    showDetail();
    showState();
    redraw(isBrief() != brief ? m_window->portRect : brief ? kAboutAt : kGroupAt);
}

void MainWindow::click(const EventRecord& event)
{
    SetPort(m_window);

    Point at = event.where;

    GlobalToLocal(&at);

    if (m_tab != Tab::Software && m_list.holds(at))
    {
        m_list.click(at);
        return selected(m_list.chosen());
    }

    short part = 0;
    const ControlHandle control = FindControlUnderMouse(at, m_window, &part);

    if (m_tab == Tab::Software && control != m_tabs && control != m_buttons[0].control &&
        control != m_buttons[1].control)
    {
        if (const auto action = m_shelf.click(at, control, short(event.modifiers)))
        {
            act(*action);
        }

        return;
    }

    if (!control)
    {
        return;
    }

    if (m_list.owns(control))
    {
        return m_list.scroll(at, short(event.modifiers));
    }

    if (m_notes.owns(control))
    {
        return m_notes.click(at, short(event.modifiers));
    }

    const short pressed = HandleControlClick(control, at, short(event.modifiers), nullptr);

    if (control == m_tabs && GetControlValue(m_tabs) != int(m_tab) + 1)
    {
        return openTab(GetControlValue(m_tabs) - 1);
    }

    if (control == m_find && pressed == kButtonPart)
    {
        return find();
    }

    if (control == m_act && pressed == kButtonPart)
    {
        return m_tab == Tab::Updates    ? act(Action::Install)
               : m_tab == Tab::Programs ? endProgram()
               : m_tab == Tab::Files    ? act(Action::Stop)
                                        : subjects();
    }

    for (const Button& b : m_buttons)
    {
        if (b.control == control && pressed == kButtonPart)
        {
            return act(b.action);
        }
    }
}

// Up and down choose, left, right and Tab change the tab, and Return presses the button with the ring. Among the icons,
// all arrows choose.
void MainWindow::key(char c)
{
    const auto move = [this](int by)
    {
        m_list.move(by);
        selected(m_list.chosen());
    };

    SetPort(m_window);

    constexpr char kTab = 0x09;
    if (c == kTab)
    {
        return openTab((int(m_tab) + 1) % Contents::kTabs);
    }

    if (m_tab == Tab::Software)
    {
        if (const auto action = m_shelf.key(c))
        {
            act(*action);
        }

        return;
    }

    switch (c)
    {
    case 0x1e:
        return move(-1);
    case 0x1f:
        return move(1);
    case 0x0b:
        return move(-m_list.page());
    case 0x0c:
        return move(m_list.page());
    case 0x1c:
        return openTab((int(m_tab) + Contents::kTabs - 1) % Contents::kTabs);
    case 0x1d:
        return openTab((int(m_tab) + 1) % Contents::kTabs);
    case 0x0d:
    case 0x03:
        break;
    default:
        return;
    }

    if (!can(Action::UpdateAll))
    {
        return;
    }

    Controls::press(m_buttons[0].control);
    act(Action::UpdateAll);
}

} // namespace updraft::macos9
