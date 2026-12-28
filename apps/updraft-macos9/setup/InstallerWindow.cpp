#include "InstallerWindow.h"

#include "Controls.h"
#include "Ink.h"
#include "MacFile.h"
#include "MacSystem.h"
#include "Platinum.h"
#include "PopUp.h"
#include "FileDialog.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <Icons.h>
#include <Quickdraw.h>

namespace updraft::macos9
{

using namespace platinum;

namespace
{

constexpr Rect kWindowAt = { 0, 0, 284, 440 };
constexpr Rect kHeaderAt = { 0, 0, 44, 440 }; // as Apple's own installers have it
constexpr Rect kIconAt = { 6, 14, 38, 46 };
constexpr Rect kTextAt = { 60, 20, 132, 420 };
constexpr Rect kDiskAt = { 136, 20, 156, 240 };
constexpr Rect kLogAt = { 56, 20, 236, 420 };
constexpr Rect kStartsAt = { 60, 20, 78, 420 };
constexpr Rect kNoStartAt = { 78, 38, 92, 420 };
constexpr Rect kJoinsAt = { 102, 20, 120, 420 };
constexpr Rect kChooseAt = { 126, 38, 146, 128 };
constexpr Rect kFleetAt = { 154, 38, 212, 420 };
constexpr Rect kTickAt = { 164, 20, 182, 420 };
constexpr Rect kFileAt = { 86, 20, 102, 420 };
constexpr Rect kFileBarAt = { 106, 20, 118, 420 };
constexpr Rect kAllAt = { 136, 20, 152, 420 };
constexpr Rect kBarAt = { 156, 20, 168, 420 };
constexpr Rect kProblemAt = { 214, 20, 238, 420 };
constexpr Rect kUninstallAt = { 248, 20, 268, 120 };
constexpr Rect kShowLogAt = { 248, 20, 268, 110 };
constexpr Rect kCancelAt = { 248, 176, 268, 246 };
constexpr Rect kBackAt = { 248, 260, 268, 330 };
constexpr Rect kNextAt = { 248, 346, 268, 420 };

WindowPtr newWindow(ControlHandle* root)
{
    Rect at = kWindowAt;
    const Rect screen = qd.screenBits.bounds;

    OffsetRect(&at, short((screen.right - at.right) / 2), short(std::max(48, (screen.bottom - at.bottom) / 3)));

    const WindowPtr window =
        MacSystem::color()
            ? NewCWindow(nullptr, &at, "\pUpdraft Installer", false, noGrowDocProc, WindowPtr(-1), true, 0)
            : NewWindow(nullptr, &at, "\pUpdraft Installer", false, noGrowDocProc, WindowPtr(-1), true, 0);

    SetThemeWindowBackground(window, kDialogBackground, false);
    CreateRootControl(window, root);
    SetPort(window);
    return window;
}

} // namespace

InstallerWindow::InstallerWindow(const std::string& file)
    : m_installation(m_host, m_system, file),
      m_disks(SetupSystem::disks()),
      m_window(newWindow(&m_root)),
      m_text(add(kStaticText, kTextAt)),
      m_starts(add(kCheckBox, kStartsAt)),
      m_noStart(add(kStaticText, kNoStartAt, "", true)),
      m_joins(add(kCheckBox, kJoinsAt, "Join a fleet")),
      m_choose(add(kPushButton, kChooseAt, "Choose\xC9")),
      m_fleet(add(kStaticText, kFleetAt, "", true)),
      m_tick(add(kCheckBox, kTickAt)),
      m_file(add(kStaticText, kFileAt)),
      m_fileBar(add(kProgressBar, kFileBarAt)),
      m_all(add(kStaticText, kAllAt)),
      m_bar(add(kProgressBar, kBarAt)),
      m_problem(add(kStaticText, kProblemAt, "", true)),
      m_uninstall(add(kPushButton, kUninstallAt, "Uninstall\xC9")),
      m_showLog(add(kPushButton, kShowLogAt, "Show Log")),
      m_cancel(add(kPushButton, kCancelAt, "Cancel")),
      m_back(add(kPushButton, kBackAt, "Go Back")),
      m_next(add(kPushButton, kNextAt)),
      m_log(m_window, m_root, kLogAt)
{
    m_log.show("");
    SetControlMaximum(m_bar, 100);
    SetControlMaximum(m_fileBar, 100);
    Controls::ring(m_next, true);

    m_host.setupWork()->changed = [this]
    {
        progress(*m_host.setupWork());
    };

    show();
    ShowWindow(m_window);
}

ControlHandle InstallerWindow::add(short kind, const Rect& at, const char* title, bool small) const
{
    return Controls::add(m_window, { kind, 0, 1, small }, at, title, nullptr);
}

std::string InstallerWindow::plain(std::string label)
{
    std::erase(label, '&');
    return label == "Next >" ? "Continue" : label == "Finish" ? "Quit" : label;
}

InstallerWindow::Look InstallerWindow::look() const
{
    if (m_removal)
    {
        using Step = legacy::Removal::Page;

        const Step page = m_removal->page();
        const bool finished = page == Step::Finished;
        const std::string why = m_removal->whyNot();
        return
        {
            m_removal->title(), m_removal->text(), finished ? "Quit" : "Uninstall", why,
            page != Step::Removing && why.empty(), page == Step::Ask, finished, m_removal->worked()
        };
    }

    const Page page = m_installation.page();
    std::string text = m_installation.text();

    if (page == Page::Folder)
    {
        text += "\n\n" + m_installation.folder();
    }

    // what is wrong with the fleet's file is said right below it
    return
    {
        m_installation.title(), text, plain(m_installation.nextLabel()),
        page == Page::Options ? std::string() : m_installation.whyNot(), m_installation.mayGoOn(),
        m_installation.mayGoBack(), page == Page::Finished, m_installation.worked()
    };
}

void InstallerWindow::see(ControlHandle control, bool there) const
{
    SetControlVisibility(control, there, false);
}

void InstallerWindow::show()
{
    const Look now = look();
    const bool options = !m_removal && m_installation.page() == Page::Options;
    const bool asks = m_removal && m_removal->page() == legacy::Removal::Page::Ask;
    const bool opens = mayOpen();

    m_header = now.title;
    Controls::text(m_text, base::Text::replaceAll(now.text, "\n", "\r"));
    see(m_text, !options && !m_reads);
    showOptions(options);
    Controls::title(m_tick, asks ? plain(legacy::Removal::allLabel()) : "Open Updraft");
    SetControlValue(m_tick, asks ? m_removal->all() : m_opens);
    see(m_tick, (asks || opens) && !m_reads);

    for (const ControlHandle c : { m_file, m_fileBar, m_all, m_bar })
    {
        see(c, m_working);
    }

    showButtons(now);
    redraw();
}

void InstallerWindow::showOptions(bool there)
{
    const std::string noStart = m_installation.noStart();
    const std::string file = m_installation.fleetFile();
    const std::string name = file.empty() ? file : file.substr(file.rfind(':') + 1) + "\r";

    Controls::title(m_starts, plain(m_installation.startLabel()));
    SetControlValue(m_starts, m_installation.starts());
    Controls::enable(m_starts, noStart.empty());
    Controls::text(m_noStart, noStart);
    SetControlValue(m_joins, m_installation.joins());
    Controls::text(m_fleet, name + m_installation.fleetText());

    see(m_starts, there);
    see(m_noStart, there && !noStart.empty());
    see(m_joins, there);
    see(m_choose, there && m_installation.joins());
    see(m_fleet, there && m_installation.joins());
}

void InstallerWindow::showButtons(const Look& look)
{
    Controls::text(m_problem, look.problem);
    Controls::title(m_next, look.next);
    Controls::enable(m_next, look.can && !m_working);
    Controls::enable(m_back, look.back && !m_working);
    Controls::enable(m_cancel, !m_working);
    see(m_back, !look.finished);
    see(m_cancel, !look.finished);
    see(m_uninstall, canUninstall());
    see(m_showLog, look.finished);
    see(m_problem, !m_reads); // it would paint over the end of the log
    Controls::title(m_showLog, m_reads ? "Hide Log" : "Show Log");
}

// Other programs go on meanwhile, and this window is drawn when it comes out from under theirs.
void InstallerWindow::progress(const legacy::SetupWork& work)
{
    const Boolean unknown = work.percent() < 0;

    SetControlData(m_bar, kWholeControl, kIndeterminateTag, sizeof unknown, &unknown);
    SetControlValue(m_bar, short(std::max(0, work.percent())));
    SetControlValue(m_fileBar, short(std::max(0, work.filePercent())));
    Controls::text(m_file, work.fileLine());
    Controls::text(m_all, work.allLine());
    SetPort(m_window);

    for (const Rect* at : { &kFileAt, &kFileBarAt, &kAllAt, &kBarAt })
    {
        InvalRect(at);
    }

    draw();
    IdleControls(m_window);

    constexpr short kOfTheSystem = short(1 << osEvt);
    EventRecord event;
    if (WaitNextEvent(short(updateMask | activMask | kOfTheSystem), &event, 0, nullptr))
    {
        handle(event);
    }
}

void InstallerWindow::handle(EventRecord& e)
{
    constexpr unsigned long kSuspendOrResume = 1;
    constexpr unsigned long kResume = 1;
    switch (e.what)
    {
    case mouseDown:
        return mouse(e);
    case keyDown:
        return key(e);
    case updateEvt:
        return draw();
    case activateEvt:
        return activate(e.modifiers & activeFlag);
    case osEvt:
        if (e.message >> 24 == kSuspendOrResume)
        {
            activate(e.message & kResume);
        }

        return;
    default:
        return;
    }
}

void InstallerWindow::activate(bool active)
{
    m_active = active;
    SetThemeWindowBackground(m_window, active ? kDialogBackground : kInactiveDialogBackground, false);
    Controls::enable(m_root, active);
    redraw();
}

void InstallerWindow::mouse(EventRecord& e)
{
    WindowPtr at = nullptr;
    const short part = FindWindow(e.where, &at);

    if (at != m_window)
    {
        return;
    }

    if (part == inDrag)
    {
        return DragWindow(at, e.where, &qd.screenBits.bounds);
    }

    if (part == inGoAway && mayClose() && TrackGoAway(at, e.where))
    {
        return leave();
    }

    if (part != inContent)
    {
        return;
    }

    SetPort(m_window);

    Point here = e.where;

    GlobalToLocal(&here);
    click(here, short(e.modifiers));
}

void InstallerWindow::click(Point at, short modifiers)
{
    if (!m_removal && m_installation.page() == Page::Folder && PtInRect(at, &kDiskAt))
    {
        return chooseDisk();
    }

    short part = 0;
    const ControlHandle control = FindControlUnderMouse(at, m_window, &part);

    if (control && m_log.owns(control))
    {
        return m_log.click(at, modifiers);
    }

    if (control && HandleControlClick(control, at, modifiers, nullptr))
    {
        pressed(control);
    }
}

void InstallerWindow::pressed(ControlHandle control)
{
    if (control == m_next)
    {
        return goOn();
    }

    if (control == m_back)
    {
        return goBack();
    }

    if (control == m_cancel)
    {
        return leave();
    }

    if (control == m_uninstall)
    {
        return uninstall();
    }

    if (control == m_showLog)
    {
        return showLog();
    }

    if (control == m_choose)
    {
        return chooseFleet();
    }

    if (control == m_starts)
    {
        m_installation.setStarts(!m_installation.starts());
    }
    else if (control == m_joins)
    {
        m_installation.setJoins(!m_installation.joins());
    }
    else if (control == m_tick && m_removal)
    {
        m_removal->setAll(!m_removal->all());
    }
    else if (control == m_tick)
    {
        m_opens = !m_opens;
    }

    show();
}

// Return goes on, Escape and Command-period cancel, the left arrow goes back.
void InstallerWindow::key(const EventRecord& e)
{
    const char c = char(e.message & charCodeMask);

    if (c == 0x1b || (c == '.' && e.modifiers & cmdKey))
    {
        return leave();
    }

    if ((c == 'l' || c == 'L') && e.modifiers & cmdKey && look().finished)
    {
        return showLog(); // as in the Installer of Mac OS X
    }

    if (c == 0x1c && look().back)
    {
        return goBack();
    }

    if ((c == 0x0d || c == 0x03) && look().can)
    {
        Controls::press(m_next);
        goOn();
    }
}

void InstallerWindow::leave()
{
    m_done = mayClose();

    if (!look().finished)
    {
        m_opens = false;
    }
}

bool InstallerWindow::mayOpen() const
{
    return !m_removal && m_installation.worked() && !m_installation.restart() && !MacSystem::before7();
}

std::string InstallerWindow::opens() const
{
    return mayOpen() && m_opens ? m_installation.folder() : std::string();
}

void InstallerWindow::goOn()
{
    if (look().finished)
    {
        return leave();
    }

    m_removal ? m_removal->goOn() : m_installation.goOn();
    m_working = m_removal || m_installation.page() == Page::Installing;
    show();

    if (!m_working)
    {
        return;
    }

    SetCursor(*GetCursor(watchCursor));
    m_removal ? m_removal->remove() : m_installation.install();
    m_working = false;
    InitCursor();
    show();
}

void InstallerWindow::goBack()
{
    if (m_removal)
    {
        m_removal.reset();
    }
    else
    {
        m_installation.goBack();
    }

    show();
}

// In this window: not every Mac has a program that opens the file.
void InstallerWindow::showLog()
{
    m_reads = !m_reads;
    m_log.show(m_reads ? m_host.setupWork()->text("\r") : std::string());
    show();
}

void InstallerWindow::uninstall()
{
    m_removal = std::make_unique<legacy::Removal>(m_host, m_system, m_installation.folder());
    show();
}

int InstallerWindow::disk() const
{
    const std::string name = m_installation.folder().substr(0, m_installation.folder().find(':'));
    const auto found = std::find(m_disks.begin(), m_disks.end(), name);

    return found == m_disks.end() ? -1 : int(found - m_disks.begin());
}

void InstallerWindow::chooseDisk()
{
    const int chosen = PopUp::choose(kDisks, kDiskAt, m_disks, disk());
    if (chosen >= 0 && chosen != disk())
    {
        m_installation.setFolder(SetupSystem::folderOn(m_disks[std::size_t(chosen)]));
    }

    show();
}

void InstallerWindow::chooseFleet()
{
    std::string file;
    if (FileDialog::pick(0, &file))
    {
        m_installation.setFleetFile(file);
    }

    show();
}

void InstallerWindow::redraw()
{
    SetPort(m_window);
    InvalRect(&m_window->portRect);
    draw();
}

void InstallerWindow::drawHeader() const
{
    constexpr RGBColor kLavender = { 0xcccc, 0xcccc, 0xffff };

    Ink::use(MacSystem::color() ? kLavender : Ink::kWhite);
    PaintRect(&kHeaderAt);
    Ink::use(Ink::kBlack);
    MoveTo(kHeaderAt.left, kHeaderAt.bottom);
    LineTo(kHeaderAt.right, kHeaderAt.bottom);

    constexpr short kIcon = 128; // drawn as it is, without an alignment or a change
    if (!MacSystem::before7())
    {
        PlotIconID(&kIconAt, 0, 0, kIcon);
    }
    else if (const Handle plain = GetResource('ICN#', kIcon))
    {
        PlotIcon(&kIconAt, plain);
    }

    constexpr short kBaseline = 27;
    Str255 title;

    MacFile::pstring(m_header, title);
    TextFont(systemFont);
    TextSize(0);
    TextMode(srcOr);
    MoveTo(short(kIconAt.right + 14), kBaseline);
    DrawString(title);
}

void InstallerWindow::draw()
{
    SetPort(m_window);
    BeginUpdate(m_window);
    EraseRect(&m_window->portRect);
    drawHeader();
    UpdateControls(m_window, m_window->visRgn);
    drawOver();
    SetPort(m_window);
    m_log.draw(m_active);

    if (!m_removal && m_installation.page() == Page::Folder && disk() >= 0)
    {
        PopUp::draw(kDiskAt, m_disks[std::size_t(disk())], m_active);
    }

    EndUpdate(m_window);
}

} // namespace updraft::macos9
