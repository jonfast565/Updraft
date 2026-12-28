#include "InstallerWindow.h"

#include "Controls.h"
#include "MacFile.h"
#include "MacSystem.h"
#include "Platinum.h"
#include "PopUp.h"
#include "FileDialog.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <Quickdraw.h>

namespace updraft::macos9
{

using namespace platinum;

namespace
{

constexpr Rect kWindowAt = { 0, 0, 270, 440 };
constexpr Rect kTitleAt = { 16, 20, 34, 420 };
constexpr Rect kTextAt = { 46, 20, 118, 420 };
constexpr Rect kDiskAt = { 122, 20, 142, 240 };
constexpr Rect kStartsAt = { 46, 20, 64, 420 };
constexpr Rect kNoStartAt = { 64, 38, 78, 420 };
constexpr Rect kJoinsAt = { 88, 20, 106, 420 };
constexpr Rect kChooseAt = { 112, 38, 132, 128 };
constexpr Rect kFleetAt = { 140, 38, 198, 420 };
constexpr Rect kTickAt = { 150, 20, 168, 420 };
constexpr Rect kBarAt = { 150, 20, 162, 420 };
constexpr Rect kProblemAt = { 200, 20, 224, 420 };
constexpr Rect kUninstallAt = { 234, 20, 254, 120 };
constexpr Rect kCancelAt = { 234, 176, 254, 246 };
constexpr Rect kBackAt = { 234, 260, 254, 330 };
constexpr Rect kNextAt = { 234, 346, 254, 420 };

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
      m_title(add(kStaticText, kTitleAt)),
      m_text(add(kStaticText, kTextAt)),
      m_starts(add(kCheckBox, kStartsAt)),
      m_noStart(add(kStaticText, kNoStartAt, "", true)),
      m_joins(add(kCheckBox, kJoinsAt, "Join a fleet")),
      m_choose(add(kPushButton, kChooseAt, "Choose\xC9")),
      m_fleet(add(kStaticText, kFleetAt, "", true)),
      m_tick(add(kCheckBox, kTickAt)),
      m_bar(add(kProgressBar, kBarAt)),
      m_problem(add(kStaticText, kProblemAt, "", true)),
      m_uninstall(add(kPushButton, kUninstallAt, "Uninstall\xC9")),
      m_cancel(add(kPushButton, kCancelAt, "Cancel")),
      m_back(add(kPushButton, kBackAt, "Back")),
      m_next(add(kPushButton, kNextAt))
{
    SetControlMaximum(m_bar, 100);
    Controls::ring(m_next, true);
    m_host.shows = [this](const std::string& what, int percent)
    {
        progress(what, percent);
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
    return label.ends_with(" >") ? label.substr(0, label.size() - 2) : label;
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
            m_removal->title(), m_removal->text(), finished ? "Finish" : "Uninstall", why,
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
    Controls::text(m_title, now.title);
    Controls::text(m_text, base::Text::replaceAll(now.text, "\n", "\r"));
    see(m_text, !options);
    showOptions(options);
    Controls::title(m_tick, asks ? plain(legacy::Removal::allLabel()) : "Open Updraft");
    SetControlValue(m_tick, asks ? m_removal->all() : m_opens);
    see(m_tick, asks || opens);
    see(m_bar, m_working);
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
}

// Other programs go on meanwhile, and this window is drawn when it comes out from under theirs.
void InstallerWindow::progress(const std::string& what, int percent)
{
    const Boolean unknown = percent < 0;
    SetControlData(m_bar, kWholeControl, kIndeterminateTag, sizeof unknown, &unknown);
    SetControlValue(m_bar, short(std::max(0, percent)));
    Controls::text(m_problem, what);
    SetPort(m_window);
    InvalRect(&kProblemAt);
    InvalRect(&kBarAt);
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

    if (part == inContent)
    {
        SetPort(m_window);
        Point here = e.where;
        GlobalToLocal(&here);
        click(here, short(e.modifiers));
    }
}

void InstallerWindow::click(Point at, short modifiers)
{
    if (!m_removal && m_installation.page() == Page::Folder && PtInRect(at, &kDiskAt))
    {
        return chooseDisk();
    }

    short part = 0;
    const ControlHandle control = FindControlUnderMouse(at, m_window, &part);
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

void InstallerWindow::draw()
{
    SetPort(m_window);
    BeginUpdate(m_window);
    EraseRect(&m_window->portRect);
    UpdateControls(m_window, m_window->visRgn);
    drawOver();
    SetPort(m_window);

    if (!m_removal && m_installation.page() == Page::Folder && disk() >= 0)
    {
        PopUp::draw(kDiskAt, m_disks[std::size_t(disk())], m_active);
    }

    EndUpdate(m_window);
}

} // namespace updraft::macos9
