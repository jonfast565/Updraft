#include "MainWindow.h"

#include "MacFile.h"
#include "MacSystem.h"
#include "updraft/base/Text.h"

#include <Icons.h>
#include <OSUtils.h>

namespace updraft::macos9 {

using namespace platinum;
using lite::Contents;
using lite::View;

namespace {

constexpr short kWindow = 128;
constexpr Rect kTabsAt = {12, 12, 356, 588}, kListAt = {50, 28, 194, 572}, kLongListAt = {50, 28, 340, 572}, kGroupAt = {204, 28, 344, 572};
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

MainWindow::MainWindow(lite::Cli &cli, Question::Clock now)
    : m_cli(cli), m_now(std::move(now)), m_window(newWindow(&m_root)), m_tabs(add(kLargeTabs, kTabsAt, "", nullptr, false, 0, Contents::kTabs)),
      m_group(add(kTitledGroupBox, kGroupAt, "", m_tabs)), m_text(add(kStaticText, kTextAt, "", m_group, true)),
      m_status(add(kStaticText, kStatusAt, "", nullptr, true)), m_place(add(kStaticText, kPlaceAt, "", nullptr, true)), m_progress(add(kProgressBar, kProgressAt, "", nullptr)), m_all(add(kProgressBar, kAllAt, "", nullptr)),
      m_buttons{{Action::UpdateAll, add(kPushButton, kUpdateAt, "Update Now", nullptr)},
                {Action::Check, add(kPushButton, kCheckAt, "Check Now", nullptr)},
                {Action::Install, add(kPushButton, kInstallAt, "Install Now", m_group)}},
      m_list(m_window, m_tabs), m_notes(m_window, m_group, kNotesAt)
{
    const Boolean yes = true;
    for (const ControlHandle bar : {m_progress, m_all}) SetControlMaximum(bar, 100);
    showProgress();
    SetControlData(m_buttons[0].control, kWholeControl, kDefaultTag, sizeof yes, &yes);
    addTabs();
    m_contents.show(m_cli.view());
    openTab(0);
    showState();
    ShowWindow(m_window);
}

ControlHandle MainWindow::add(short kind, const Rect &place, const char *title, ControlHandle inside, bool small, short value, short most)
{
    Str255 name;
    MacFile::pstring(title, name);
    const ControlHandle c = control(m_window, place, name, value, most, kind, 0);
    const FontStyle style = {kUseFont, kSmallSystemFont, 0, 0, 0, 0, {}, {}};
    if (inside) EmbedControl(c, inside);
    if (small) SetControlFontStyle(c, &style);
    return c;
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

void MainWindow::text(ControlHandle control, const std::string &s)
{
    SetControlData(control, kWholeControl, kTextTag, long(s.size()), s.data());
}

// The list has the whole tab, except above what is said about a product.
void MainWindow::openTab(int tab)
{
    m_tab = Tab(tab);
    SetControlValue(m_tabs, short(tab + 1));
    SetControlVisibility(m_group, m_tab == Tab::Updates, false);
    m_list.place(m_tab == Tab::Updates ? kListAt : kLongListAt);
    showList();
    showDetail();
    redraw();
}

void MainWindow::showList()
{
    const auto rows = m_contents.rows(m_tab);
    const bool choose = m_tab == Tab::Updates ? !m_contents.selected().empty() : m_tab == Tab::History && !rows.empty();
    m_list.fill(Contents::columns(m_tab), rows, !choose ? -1 : m_tab == Tab::Updates ? m_contents.row() : 0);
}

void MainWindow::showDetail()
{
    const Contents::Detail detail = m_contents.detail();
    Str255 title;
    MacFile::pstring(detail.title, title);
    SetControlTitle(m_group, title);
    text(m_text, detail.text);
    m_notes.show(base::Text::replaceAll(detail.notes, "\n", "\r"));
}

void MainWindow::showState()
{
    text(m_status, m_contents.status());
    text(m_place, m_contents.place());
    SetControlVisibility(m_place, !m_contents.isBusy(), false);
    SetControlVisibility(m_progress, m_contents.isBusy(), false);
    SetControlVisibility(m_all, m_contents.isBusy() && m_contents.bars().several(), false);
    for (const Button &b : m_buttons) enable(b.control, m_contents.can(b.action));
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
    m_list.draw(m_active);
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
    enable(m_root, active);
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
    text(m_status, m_contents.status());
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
    showList();
    showDetail();
    showState();
    redraw();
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
    if (m_list.holds(at)) {
        m_list.click(at);
        return selected(m_list.chosen());
    }
    short part = 0;
    const ControlHandle control = FindControlUnderMouse(at, m_window, &part);
    if (!control) return;
    if (m_list.owns(control)) return m_list.scroll(at, short(event.modifiers));
    if (m_notes.owns(control)) return m_notes.click(at, short(event.modifiers));
    const short pressed = HandleControlClick(control, at, short(event.modifiers), nullptr);
    if (control == m_tabs && GetControlValue(m_tabs) != int(m_tab) + 1) return openTab(GetControlValue(m_tabs) - 1);
    for (const Button &b : m_buttons)
        if (b.control == control && pressed == kButtonPart) return act(b.action);
}

// Up and down choose, left and right change the tab, and Return presses the button with the ring.
void MainWindow::key(char c)
{
    const auto move = [this](int by) { m_list.move(by); selected(m_list.chosen()); };
    SetPort(m_window);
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
    long ended = 0;
    HiliteControl(m_buttons[0].control, kButtonPart);
    Delay(8, &ended);
    HiliteControl(m_buttons[0].control, 0);
    act(Action::UpdateAll);
}

} // namespace updraft::macos9
