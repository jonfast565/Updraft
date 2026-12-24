#include "MainWindow.h"

#include "Controls.h"
#include "MacFile.h"
#include "MacSystem.h"
#include "updraft/base/Text.h"

#include <Icons.h>

namespace updraft::macos9 {

using namespace platinum;
using lite::Contents;
using lite::View;

namespace {

constexpr short kWindow = 128;
constexpr Rect kTabsAt = {12, 12, 356, 588}, kWhatAt = {49, 28, 65, 464}, kFindAt = {45, 476, 65, 572}, kListAt = {70, 28, 196, 572}, kLongListAt = {70, 28, 340, 572}, kWholeAt = {50, 28, 340, 572}, kGroupAt = {204, 28, 344, 572};
constexpr Rect kIconAt = {230, 42, 262, 74}, kTextAt = {230, 88, 274, 452}, kNotesAt = {278, 88, 336, 558}, kInstallAt = {230, 462, 250, 558};
constexpr Rect kStatusAt = {366, 14, 380, 366}, kPlaceAt = {382, 14, 396, 366}, kProgressAt = {384, 14, 396, 366}, kAllAt = {400, 14, 412, 366};
constexpr Rect kCheckAt = {376, 382, 396, 478}, kUpdateAt = {376, 490, 396, 586};

short iconOf(View::Tone tone)   // the system's own: 0 stop, 1 note, 2 caution
{
    return tone == View::Tone::Danger ? 0 : tone == View::Tone::Warning ? 2 : 1;
}

WindowPtr newWindow(ControlHandle *root)
{
    const WindowPtr w = MacSystem::color() ? GetNewCWindow(kWindow, nullptr, WindowPtr(-1)) : GetNewWindow(kWindow, nullptr, WindowPtr(-1));
    SetThemeWindowBackground(w, kDialogBackground, false);
    CreateRootControl(w, root);
    SetPort(w);
    return w;
}

} // namespace

MainWindow::MainWindow(lite::Cli &cli, lite::Host &host, const std::string &folder)
    : m_cli(cli), m_now([&host] { return host.now(); }), m_window(newWindow(&m_root)), m_tabs(Controls::add(m_window, {kLargeTabs, 0, Contents::kTabs}, kTabsAt, "", nullptr)),
      m_what(Controls::add(m_window, {kStaticText, 0, 1, true}, kWhatAt, "", m_tabs)), m_find(Controls::add(m_window, {kPushButton}, kFindAt, "Find\xC9", m_tabs)),
      m_group(Controls::add(m_window, {kTitledGroupBox}, kGroupAt, "", m_tabs)), m_text(Controls::add(m_window, {kStaticText, 0, 1, true}, kTextAt, "", m_group)),
      m_status(Controls::add(m_window, {kStaticText, 0, 1, true}, kStatusAt, "", nullptr)), m_place(Controls::add(m_window, {kStaticText, 0, 1, true}, kPlaceAt, "", nullptr)),
      m_progress(Controls::add(m_window, {kProgressBar}, kProgressAt, "", nullptr)), m_all(Controls::add(m_window, {kProgressBar}, kAllAt, "", nullptr)),
      m_buttons{{Action::UpdateAll, Controls::add(m_window, {kPushButton}, kUpdateAt, "Update Now", nullptr)},
                {Action::Check, Controls::add(m_window, {kPushButton}, kCheckAt, "Check Now", nullptr)},
                {Action::Install, Controls::add(m_window, {kPushButton}, kInstallAt, "Install Now", m_group)}},
      m_list(m_window, m_tabs), m_notes(m_window, m_group, kNotesAt), m_shelf(m_window, m_tabs, m_contents, host, folder, [this](const Rect &part) { redraw(part); })
{
    for (const ControlHandle bar : {m_progress, m_all}) SetControlMaximum(bar, 100);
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
    for (short i = 0; i < Contents::kTabs; ++i) {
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
    SetControlVisibility(m_group, m_tab == Tab::Updates, false);
    const bool seeks = m_tab == Tab::Updates || m_tab == Tab::History;   // the shelf has its own
    for (const ControlHandle c : {m_what, m_find}) SetControlVisibility(c, seeks, false);
    m_list.place(m_tab == Tab::Updates ? kListAt : seeks ? kLongListAt : kWholeAt);
    m_list.show(m_tab != Tab::Software);
    m_shelf.show(m_tab == Tab::Software);
    Controls::ring(m_buttons[0].control, m_tab != Tab::Software);   // Return does what belongs to the tab
    showList();
    showDetail();
    redraw();
}

void MainWindow::showList()
{
    if (m_tab == Tab::Software) return;
    if (Contents::canSeek(m_tab)) Controls::text(m_what, ShelfPane::what(m_contents, m_tab));
    const auto rows = m_contents.rows(m_tab);
    const bool choose = m_tab == Tab::Updates ? !m_contents.selected().empty() : m_tab == Tab::History && !rows.empty();
    m_list.fill(Contents::columns(m_tab), rows, !choose ? -1 : m_tab == Tab::Updates ? m_contents.row() : 0, choose);
}

void MainWindow::showDetail()
{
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
    for (const Button &b : m_buttons) Controls::enable(b.control, m_contents.can(b.action));
    m_shelf.showChosen();
}

void MainWindow::redraw() { redraw(m_window->portRect); }

void MainWindow::redraw(const Rect &part)
{
    SetPort(m_window);
    InvalRect(&part);
    update();   // now: no event comes while the engine works
}

void MainWindow::update()
{
    SetPort(m_window);
    BeginUpdate(m_window);
    EraseRect(&m_window->portRect);
    UpdateControls(m_window, m_window->visRgn);
    drawOver();
    m_tab == Tab::Software ? m_shelf.draw(m_active) : m_list.draw(m_active);
    if (m_tab == Tab::Updates) {
        drawIcon();
        m_notes.draw(m_active);
    }
    EndUpdate(m_window);
}

void MainWindow::drawIcon() const
{
    const short number = iconOf(m_contents.detail().tone);
    if (!MacSystem::color() || MacSystem::before7()) {
        const Handle plain = GetIcon(number);
        if (plain) PlotIcon(&kIconAt, plain);
        return;
    }
    if (const CIconHandle icon = GetCIcon(number)) {
        PlotCIcon(&kIconAt, icon);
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
    if (m_contents.bars().progress(percent)) showProgress();
    working({});
}

void MainWindow::showProgress()
{
    const Boolean unknown = m_contents.bars().percent() < 0;
    if (unknown != m_unknown) SetControlData(m_progress, kWholeControl, kIndeterminateTag, sizeof unknown, &unknown);
    m_unknown = unknown;
    SetControlValue(m_progress, short(std::max(0, m_contents.bars().percent())));
    Controls::text(m_status, m_contents.status());
    redraw(kStatusAt);
    redraw(kProgressAt);
    SetControlValue(m_all, short(m_contents.bars().all()));
    SetControlVisibility(m_all, m_contents.isBusy() && m_contents.bars().several(), false);
    redraw(kAllAt);
}

void MainWindow::working(const std::string &what)
{
    const std::string said = m_contents.status();
    m_contents.bars().working(what);
    if (m_contents.status() != said) showProgress();
    GrafPtr before = nullptr;
    GetPort(&before);
    SetPort(m_window);
    IdleControls(m_window);   // the progress bar moves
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
    if (m_tab != Tab::Updates && m_tab != Tab::History) return shelf().find();
    const char *where = m_tab == Tab::Updates ? "Find these words in the name, the versions, the channel or the state. Nothing: show all."
                                              : "Find these words in the date, the product, the version, the result or the note. Nothing: show all.";
    std::string answer;
    if (Question::ask(Action::Get, {m_tab == Tab::Updates ? "Find Updates" : "Find in the History", where, "Find", m_contents.sought(m_tab), true}, m_now, &answer)) m_contents.seek(m_tab, answer);
    showList();
    showDetail();
    showState();
    redraw();
}

void MainWindow::copy() const
{
    std::string text = copied();
    if (text.empty()) return;
    ZeroScrap();
    PutScrap(long(text.size()), 'TEXT', text.data());
}

void MainWindow::act(Action action)
{
    if (!m_contents.can(action)) return;
    std::string answer;
    if (const auto question = m_contents.question(action, m_now()); question && !Question::ask(action, *question, m_now, &answer)) return redraw();
    const Contents::Task task = m_contents.task(action, answer);
    m_contents.busy(task.saying);
    showState();
    redraw();
    SetCursor(*GetCursor(watchCursor));
    m_cli.run(task.arguments);
    InitCursor();
    m_contents.busy({});
    m_contents.show(m_cli.view());
    m_shelf.read();
    showList();
    showDetail();
    showState();
    redraw();
}

ShelfPane &MainWindow::shelf()
{
    if (m_tab != Tab::Software) openTab(int(Tab::Software));
    return m_shelf;
}

void MainWindow::selected(int row)
{
    if (m_tab != Tab::Updates || row < 0 || row == m_contents.row()) return;
    m_contents.select(row);
    showDetail();
    showState();
    redraw(kGroupAt);
}

void MainWindow::click(const EventRecord &event)
{
    SetPort(m_window);
    Point at = event.where;
    GlobalToLocal(&at);
    if (m_tab != Tab::Software && m_list.holds(at)) {
        m_list.click(at);
        return selected(m_list.chosen());
    }
    short part = 0;
    const ControlHandle control = FindControlUnderMouse(at, m_window, &part);
    if (m_tab == Tab::Software && control != m_tabs && control != m_buttons[0].control && control != m_buttons[1].control) {
        if (const auto action = m_shelf.click(at, control, short(event.modifiers))) act(*action);
        return;
    }
    if (!control) return;
    if (m_list.owns(control)) return m_list.scroll(at, short(event.modifiers));
    if (m_notes.owns(control)) return m_notes.click(at, short(event.modifiers));
    const short pressed = HandleControlClick(control, at, short(event.modifiers), nullptr);
    if (control == m_tabs && GetControlValue(m_tabs) != int(m_tab) + 1) return openTab(GetControlValue(m_tabs) - 1);
    if (control == m_find && pressed == kButtonPart) return find();
    for (const Button &b : m_buttons)
        if (b.control == control && pressed == kButtonPart) return act(b.action);
}

// Up and down choose, left, right and Tab change the tab, and Return presses the button with the ring. Among the icons, all arrows choose.
void MainWindow::key(char c)
{
    const auto move = [this](int by) { m_list.move(by); selected(m_list.chosen()); };
    SetPort(m_window);
    constexpr char kTab = 0x09;
    if (c == kTab) return openTab((int(m_tab) + 1) % Contents::kTabs);
    if (m_tab == Tab::Software) {
        if (const auto action = m_shelf.key(c)) act(*action);
        return;
    }
    switch (c) {
    case 0x1e: return move(-1);
    case 0x1f: return move(1);
    case 0x0b: return move(-m_list.page());
    case 0x0c: return move(m_list.page());
    case 0x1c: return openTab((int(m_tab) + Contents::kTabs - 1) % Contents::kTabs);
    case 0x1d: return openTab((int(m_tab) + 1) % Contents::kTabs);
    case 0x0d:
    case 0x03: break;
    default: return;
    }
    if (!can(Action::UpdateAll)) return;
    Controls::press(m_buttons[0].control);
    act(Action::UpdateAll);
}

} // namespace updraft::macos9
