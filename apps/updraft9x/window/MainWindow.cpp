#include "MainWindow.h"

#include "AskDialog.h"
#include "Look.h"
#include "NtSystem.h"
#include "SystemDll.h"
#include "resource.h"
#include "updraft/base/Time.h"
#include "updraft/base/Text.h"
#include "updraft/lite/Cli.h"

namespace updraft::win9x {

using lite::Contents;
using lite::View;

namespace {

constexpr const char *kClass = UPDRAFT_WINDOW_CLASS;
static_assert(IDM_EXIT == UPDRAFT_WINDOW_EXIT);
constexpr UINT kTimer = 1, kTimerStep = 150, kHourly = 2, kHour = 60 * 60 * 1000, kTrayMessage = WM_APP + 1;
constexpr struct { int id; Contents::Action action; } kActions[] = {
    {IDM_CHECK, Contents::Action::Check}, {IDM_UPDATE, Contents::Action::UpdateAll}, {IDM_INSTALL, Contents::Action::Install},
    {IDM_WINDOW, Contents::Action::NextWindow}, {IDM_LATER, Contents::Action::AtTime}, {IDM_SKIP, Contents::Action::Skip}, {IDM_UNSKIP, Contents::Action::OfferAgain},
    {IDM_CHANNEL, Contents::Action::Channel}, {IDM_AGAIN, Contents::Action::Reinstall}, {IDM_BACK, Contents::Action::RollBack},
    {IDM_GET, Contents::Action::Get}, {IDM_ASK, Contents::Action::Ask}, {IDM_REMOVE, Contents::Action::Remove}};

std::string programFolder()
{
    char path[MAX_PATH];
    const std::string s(path, GetModuleFileNameA(nullptr, path, sizeof path));
    return s.substr(0, s.rfind('\\'));
}

LPCSTR iconOf(View::Tone tone)
{
    if (tone == View::Tone::Danger) return MAKEINTRESOURCEA(32513);    // IDI_HAND, the red one
    if (tone == View::Tone::Warning) return MAKEINTRESOURCEA(32515);   // IDI_EXCLAMATION
    return MAKEINTRESOURCEA(32516);                                    // IDI_ASTERISK
}

} // namespace

HWND MainWindow::list() const { return m_tab == Tab::Software ? m_shelf.list() : item(IDC_LIST); }

int MainWindow::run(HINSTANCE program, int show, bool inTray)
{
    if (const std::string why = NtSystem::wrongProgram(); !why.empty()) return MessageBoxA(nullptr, why.c_str(), "Updraft", MB_OK | MB_ICONERROR), 1;
    if (const HWND open = FindWindowA(kClass, nullptr)) {   // one is enough: bring it forward
        if (inTray) return 0;
        ShowWindow(open, SW_RESTORE);
        SetForegroundWindow(open);
        return 0;
    }
    const auto controls = SystemDll::find<decltype(::InitCommonControls)>("comctl32.dll", "InitCommonControls");   // from NT 3.51 and Win32s 1.3 on
    if (!controls) return MessageBoxA(nullptr, (std::string("The window needs COMCTL32.DLL. Without it, ") + NtSystem::client() + " does the work.").c_str(), "Updraft", MB_OK | MB_ICONSTOP), 1;
    controls();
    MainWindow w(programFolder());
    if (!w.create(program)) return 1;
    if (!inTray || !w.m_tray.there()) ShowWindow(w.m_window, show);
    SetTimer(w.m_window, kHourly, kHour, nullptr);
    w.m_quiet = true;
    w.start(Action::Check);
    const HACCEL keys = LoadAcceleratorsA(program, MAKEINTRESOURCEA(IDA_KEYS));
    MSG m;
    while (GetMessageA(&m, nullptr, 0, 0) > 0) {
        if (TranslateAcceleratorA(w.m_window, keys, &m) || IsDialogMessageA(w.m_window, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
    return int(m.wParam);
}

bool MainWindow::create(HINSTANCE program)
{
    WNDCLASSA c = {};
    c.lpfnWndProc = DefDlgProcA;
    c.cbWndExtra = DLGWINDOWEXTRA;
    c.hInstance = m_program = program;
    c.hIcon = LoadIconA(program, MAKEINTRESOURCEA(IDI_UPDRAFT));
    c.hCursor = LoadCursorA(nullptr, reinterpret_cast<LPCSTR>(IDC_ARROW));
    c.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    c.lpszClassName = kClass;
    return RegisterClassA(&c) && CreateDialogParamA(program, MAKEINTRESOURCEA(IDD_MAIN), nullptr, &MainWindow::received, reinterpret_cast<LPARAM>(this));
}

INT_PTR CALLBACK MainWindow::received(HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_INITDIALOG) {
        reinterpret_cast<MainWindow *>(l)->m_window = window;
        SetWindowLongA(window, GWL_USERDATA, l);
    }
    auto *self = reinterpret_cast<MainWindow *>(GetWindowLongA(window, GWL_USERDATA));
    if (Look::colors(message)) return INT_PTR(Look::paper(HDC(w)));
    return self && self->handle(message, w, l);
}

bool MainWindow::handle(UINT message, WPARAM w, LPARAM l)
{
    if (m_taskbar && message == m_taskbar) return m_tray.add(m_window, kTrayMessage, LoadIconA(m_program, MAKEINTRESOURCEA(IDI_UPDRAFT))), true;
    switch (message) {
    case WM_INITDIALOG: setUp(); return false;   // the focus is on the list already
    case WM_COMMAND: command(LOWORD(w), HIWORD(w)); return true;
    case WM_NOTIFY: return notified(*reinterpret_cast<const NMHDR *>(l));
    case WM_TIMER:
        if (w == kTimer) return watch(), true;
        if (m_contents.isBusy()) return true;
        m_quiet = true;
        start(Action::Check);
        return true;
    case kTrayMessage:
        if (l == WM_LBUTTONUP) open();
        if (l == WM_RBUTTONUP) trayMenu();
        return true;
    case WM_CLOSE: close(); return true;
    case WM_DESTROY: m_tray.remove(); PostQuitMessage(0); return true;
    default: return false;
    }
}

RECT MainWindow::place(int id) const
{
    RECT r;
    GetWindowRect(item(id), &r);
    MapWindowPoints(nullptr, m_window, reinterpret_cast<POINT *>(&r), 2);
    return r;
}

void MainWindow::setUp()
{
    Look::sink(item(IDC_LIST));
    Look::sink(item(IDC_NOTES));
    Look::sink(item(IDC_SEEK));
    send(IDC_SEEK, EM_LIMITTEXT, 60);
    RECT inside;
    GetClientRect(m_window, &inside);
    int parts[] = {inside.right * 11 / 20, -1};
    send(IDC_STATUS, WM_SIZE);   // to the bottom
    send(IDC_STATUS, SB_SETPARTS, 2, reinterpret_cast<LPARAM>(parts));
    for (int i = 0; i < Contents::kTabs; ++i) {
        TCITEMA tab = {};
        tab.mask = TCIF_TEXT;
        tab.pszText = const_cast<char *>(Contents::name(Tab(i)));
        send(IDC_TABS, TCM_INSERTITEMA, WPARAM(i), reinterpret_cast<LPARAM>(&tab));
    }
    m_trayMenu = GetSubMenu(LoadMenuA(m_program, MAKEINTRESOURCEA(IDR_TRAY)), 0);
    if (const auto mark = SystemDll::find<decltype(::SetMenuDefaultItem)>("user32.dll", "SetMenuDefaultItem")) mark(m_trayMenu, IDM_OPEN, FALSE);
    m_taskbar = RegisterWindowMessageA("TaskbarCreated");
    m_tray.add(m_window, kTrayMessage, LoadIconA(m_program, MAKEINTRESOURCEA(IDI_UPDRAFT)));
    m_shelf.setUp(m_window);
    addColumns();
    showFilter(Contents::Filter::Everything);
    reload();
    SetFocus(item(IDC_LIST));
}

void MainWindow::open()
{
    ShowWindow(m_window, SW_RESTORE);
    SetForegroundWindow(m_window);
}

void MainWindow::close()
{
    if (m_tray.there()) ShowWindow(m_window, SW_HIDE);
    else DestroyWindow(m_window);
}

void MainWindow::trayMenu()
{
    POINT at;
    GetCursorPos(&at);
    SetForegroundWindow(m_window);   // else the menu stays when the person clicks elsewhere
    TrackPopupMenu(m_trayMenu, TPM_RIGHTBUTTON, at.x, at.y, 0, m_window, nullptr);
    PostMessageA(m_window, WM_NULL, 0, 0);
}

void MainWindow::showFilter(Contents::Filter filter)
{
    m_contents.filter(filter);
    const auto mark = SystemDll::find<decltype(::CheckMenuRadioItem)>("user32.dll", "CheckMenuRadioItem");
    if (mark) mark(GetMenu(m_window), IDM_ALL, IDM_PROBLEMS, IDM_ALL + UINT(filter), MF_BYCOMMAND);
    for (UINT id = IDM_ALL; !mark && id <= IDM_PROBLEMS; ++id) CheckMenuItem(GetMenu(m_window), id, id == IDM_ALL + UINT(filter) ? MF_CHECKED : MF_UNCHECKED);
    if (m_tab == Tab::History) addRows();
}

// The chosen entry of the history, or what is marked in the release notes.
void MainWindow::copy()
{
    for (const int id : {IDC_NOTES, IDC_SEEK}) if (GetFocus() == item(id)) { send(id, WM_COPY); return; }
    const std::string text = m_tab == Tab::History ? m_contents.copied(int(send(IDC_LIST, LVM_GETNEXTITEM, WPARAM(-1), LVNI_SELECTED))) : std::string();
    const HGLOBAL block = text.empty() ? nullptr : GlobalAlloc(GMEM_MOVEABLE, text.size() + 1);
    if (!block) return;
    text.copy(static_cast<char *>(GlobalLock(block)), text.size());
    static_cast<char *>(GlobalLock(block))[text.size()] = 0;
    GlobalUnlock(block);
    GlobalUnlock(block);
    const bool given = OpenClipboard(m_window) && EmptyClipboard() && SetClipboardData(CF_TEXT, block);
    CloseClipboard();
    if (!given) GlobalFree(block);
}

void MainWindow::command(int id, int what)
{
    if (id == IDC_SEEK) return what == EN_CHANGE ? seek() : setEnter();   // the others: it got the focus or lost it
    if (id == IDM_FIND) return find();
    if (id == IDCANCEL && seeking() && !m_contents.sought(m_tab).empty()) { SetDlgItemTextA(m_window, IDC_SEEK, ""); return; }   // Escape empties the search first
    if (id == IDOK && m_tab != Tab::Software) { if (send(IDC_LIST, LVM_GETITEMCOUNT) > 0) SetFocus(list()); return; }
    if (id == IDM_SHOW_ALL || id == IDM_ICONS || id == IDM_AS_LIST) openTab(int(Tab::Software));
    if (id == IDC_FIRST) return perform(m_contents.mainButton(Tab::Software).action);
    if ((m_tab == Tab::Software || id >= IDC_SHELF) && m_shelf.command(id, what)) return;
    for (const auto &a : kActions)
        if (a.id == id) return perform(a.action);
    if (id == IDM_PAUSE) return perform(m_contents.isPaused() ? Action::Resume : Action::Pause);
    if (id >= IDM_ALL && id <= IDM_PROBLEMS) return showFilter(Contents::Filter(id - IDM_ALL));
    if (id == IDM_COPY) return copy();
    if (id == IDM_OPEN) return open();
    if (id == IDM_EXIT) DestroyWindow(m_window);
    if (id == IDM_NEXT_TAB) openTab((int(m_tab) + 1) % Contents::kTabs);
    if (id == IDM_LAST_TAB) openTab((int(m_tab) + Contents::kTabs - 1) % Contents::kTabs);
    if (id == IDM_ABOUT) about();
    if (id == IDCANCEL) close();   // Close and Escape
}

bool MainWindow::notified(const NMHDR &what)
{
    if (what.idFrom == IDC_TABS && what.code == TCN_SELCHANGE) openTab(int(send(IDC_TABS, TCM_GETCURSEL)));
    if (m_shelf.notified(what)) showState();
    if (what.idFrom != IDC_LIST || m_filling || m_tab != Tab::Updates) return false;
    const auto &row = reinterpret_cast<const NMLISTVIEW &>(what);
    if (what.code == LVN_ITEMCHANGED && (row.uNewState & LVIS_SELECTED)) {
        m_contents.select(row.iItem);
        showDetail();
        showState();
    }
    return false;
}

void MainWindow::seek()
{
    if (m_filling) return;
    char text[64];
    m_contents.seek(m_tab, std::string(text, GetDlgItemTextA(m_window, IDC_SEEK, text, sizeof text)));
    if (m_tab == Tab::Software) return m_shelf.fill();
    addRows();
    showDetail();
    showState();
    setEnter();
}

void MainWindow::find()
{
    if (!Contents::canSeek(m_tab)) openTab(int(Tab::Software));
    SendMessageA(m_window, WM_NEXTDLGCTL, WPARAM(item(IDC_SEEK)), TRUE);
}

// There is no button IDOK: Enter must not install what nobody looks at, nor everything when only what was found shows.
void MainWindow::setEnter() { SendMessageA(m_window, DM_SETDEFID, m_tab == Tab::Software || seeking() || !m_contents.sought(m_tab).empty() ? IDOK : IDM_UPDATE, 0); }

// The list has the whole tab, except below the search and above what is said about a product.
void MainWindow::openTab(int tab)
{
    m_tab = Tab(tab);
    const HWND before = GetFocus();   // hidden, it would lose the focus to any button
    send(IDC_TABS, TCM_SETCURSEL, WPARAM(tab));
    const bool seeks = Contents::canSeek(m_tab);
    const RECT rows = place(IDC_LIST), detail = place(IDC_DETAIL);
    const int top = place(seeks ? IDC_SHELF : IDC_SEEK).top;
    const int gap = 6, bottom = m_tab == Tab::Updates ? detail.top - gap : detail.bottom;
    m_filling = true;
    MoveWindow(item(IDC_LIST), rows.left, top, rows.right - rows.left, bottom - top, TRUE);
    addColumns();
    SetDlgItemTextA(m_window, IDC_SEEK, m_contents.sought(m_tab).c_str());
    m_filling = false;
    addRows();
    for (const int id : {IDC_DETAIL, IDC_TONE, IDC_TEXT, IDM_INSTALL}) show(id, m_tab == Tab::Updates);
    for (const int id : {IDC_SEEK_LABEL, IDC_SEEK}) show(id, seeks);
    show(IDC_LIST, m_tab != Tab::Software);
    m_shelf.show(m_tab == Tab::Software);
    showDetail();
    if (before && !IsWindowVisible(before)) SetFocus(list());
    setEnter();
}

void MainWindow::addColumns()
{
    send(IDC_LIST, LVM_DELETEALLITEMS);
    while (send(IDC_LIST, LVM_DELETECOLUMN)) {}
    RECT inside;
    GetClientRect(item(IDC_LIST), &inside);
    const int width = inside.right - GetSystemMetrics(SM_CXVSCROLL);
    int n = 0;
    for (const Contents::Column &c : Contents::columns(m_tab)) {
        LVCOLUMNA column = {};
        column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        column.cx = width * c.percent / 100;
        column.pszText = const_cast<char *>(c.title);
        column.iSubItem = n;
        send(IDC_LIST, LVM_INSERTCOLUMNA, WPARAM(n++), reinterpret_cast<LPARAM>(&column));
    }
}

void MainWindow::addRows()
{
    if (m_tab == Tab::Software) return;   // on its own list
    m_filling = true;
    send(IDC_LIST, WM_SETREDRAW, FALSE);
    send(IDC_LIST, LVM_DELETEALLITEMS);
    int n = 0;
    for (const Contents::Row &row : m_contents.rows(m_tab)) {
        LVITEMA cell = {};
        cell.iItem = n++;
        for (const std::string &text : row) {
            cell.mask = LVIF_TEXT;
            cell.pszText = const_cast<char *>(text.c_str());
            send(IDC_LIST, cell.iSubItem == 0 ? LVM_INSERTITEMA : LVM_SETITEMA, 0, reinterpret_cast<LPARAM>(&cell));
            ++cell.iSubItem;
        }
    }
    LVITEMA chosen = {};
    chosen.state = chosen.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
    const int row = m_tab == Tab::Updates ? m_contents.row() : 0;
    if (row < n) send(IDC_LIST, LVM_SETITEMSTATE, WPARAM(row), reinterpret_cast<LPARAM>(&chosen));
    if (row < n) send(IDC_LIST, LVM_ENSUREVISIBLE, WPARAM(row), FALSE);
    send(IDC_LIST, WM_SETREDRAW, TRUE);
    InvalidateRect(item(IDC_LIST), nullptr, TRUE);
    m_filling = false;
}

void MainWindow::showDetail()
{
    if (m_tab == Tab::Software) m_shelf.showChosen();
    const Contents::Detail detail = m_contents.detail();
    SetDlgItemTextA(m_window, IDC_DETAIL, base::Text::replaceAll(detail.title, "&", "&&").c_str());
    SetDlgItemTextA(m_window, IDC_TEXT, detail.text.c_str());
    SetDlgItemTextA(m_window, IDC_NOTES, base::Text::replaceAll(detail.notes, "\n", "\r\n").c_str());
    send(IDC_TONE, STM_SETICON, reinterpret_cast<WPARAM>(LoadIconA(nullptr, iconOf(detail.tone))));
    show(IDC_NOTES, m_tab == Tab::Updates && !detail.notes.empty());
}

void MainWindow::showState()
{
    if (m_tab == Tab::Software) m_shelf.showChosen();
    const std::string status = m_contents.status(), place = m_contents.place();
    send(IDC_STATUS, SB_SETTEXTA, 0, reinterpret_cast<LPARAM>(status.c_str()));
    send(IDC_STATUS, SB_SETTEXTA, 1, reinterpret_cast<LPARAM>(place.c_str()));
    show(IDC_PROGRESS, m_contents.isBusy());
    show(IDC_PROGRESS_ALL, m_contents.isBusy() && m_contents.bars().several());
    m_tray.say(status);
    for (const HMENU menu : {GetMenu(m_window), m_trayMenu}) {
        CheckMenuItem(menu, IDM_PAUSE, m_contents.isPaused() ? MF_CHECKED : MF_UNCHECKED);
        EnableMenuItem(menu, IDM_PAUSE, m_contents.isBusy() ? MF_GRAYED : MF_ENABLED);
        for (const auto &a : kActions) EnableMenuItem(menu, UINT(a.id), m_contents.can(a.action) ? MF_ENABLED : MF_GRAYED);
    }
    for (const auto &a : kActions) {
        if (!item(a.id) || a.id == IDM_REMOVE) continue;   // only in the menu, or the shelf's
        const bool can = m_contents.can(a.action);
        if (!can && GetFocus() == item(a.id)) SendMessageA(m_window, WM_NEXTDLGCTL, WPARAM(list()), TRUE);   // a resting button would swallow every key
        EnableWindow(item(a.id), can);
    }
}

void MainWindow::reload()
{
    m_contents.read(m_client.file("status.ini"));
    m_shelf.read();
    addRows();
    showDetail();
    showState();
}

void MainWindow::perform(Action action)
{
    if (!m_contents.can(action)) return;
    std::string answer;
    const auto question = m_contents.question(action, base::Time::now());
    if (!question || AskDialog::ask(m_window, m_program, action, *question, &answer)) start(action, answer);
}

void MainWindow::start(Action action, const std::string &answer)
{
    if (!m_contents.can(action)) return;   // something may have started while the question was open
    const Contents::Task task = m_contents.task(action, answer);
    std::string why;
    if (!m_client.start(lite::Cli::commandLine(task.arguments), &why)) return say(why, MB_ICONERROR);
    m_contents.busy(task.saying);
    send(IDC_PROGRESS, PBM_SETPOS);
    showState();
    SetTimer(m_window, kTimer, kTimerStep, nullptr);
}

void MainWindow::showProgress()
{
    if (m_contents.readProgress(m_client.file("progress.ini"))) {
        const std::string status = m_contents.status();
        send(IDC_STATUS, SB_SETTEXTA, 0, reinterpret_cast<LPARAM>(status.c_str()));
        m_tray.say(status);
    }
    const lite::Bars &bars = m_contents.bars();
    if (bars.percent() >= 0) send(IDC_PROGRESS, PBM_SETPOS, WPARAM(bars.percent()));
    else send(IDC_PROGRESS, PBM_STEPIT);   // starts again at the end: how long it takes is not known
    send(IDC_PROGRESS_ALL, PBM_SETPOS, WPARAM(bars.all()));
    show(IDC_PROGRESS_ALL, m_contents.isBusy() && bars.several());
}

void MainWindow::watch()
{
    unsigned long code = 0;
    if (!m_client.ended(&code)) return showProgress();
    KillTimer(m_window, kTimer);
    m_contents.busy("");
    reload();
    const std::string why = lite::Cli::explain(int(code));
    const bool expected = m_quiet && (code == lite::Cli::NoAccess || code == lite::Cli::Busy || !IsWindowVisible(m_window));
    if (!why.empty() && !expected) say(why, MB_ICONINFORMATION);
    m_quiet = false;
    const int ready = m_contents.ready();
    if (ready > m_ready && !IsWindowVisible(m_window)) m_tray.balloon(ready == 1 ? "An update is ready" : std::to_string(ready) + " updates are ready");
    m_ready = ready;
}

void MainWindow::about() const
{
    MSGBOXPARAMSA box = {};
    box.cbSize = sizeof box;
    box.hwndOwner = m_window;
    box.hInstance = m_program;
    box.lpszCaption = "About Updraft";
    box.lpszText = "Updraft " UPDRAFT_VERSION "\nfor " UPDRAFT_SYSTEMS;
    box.dwStyle = MB_OK | MB_USERICON;
    box.lpszIcon = MAKEINTRESOURCEA(IDI_UPDRAFT);
    if (const auto show = SystemDll::find<decltype(::MessageBoxIndirectA)>("user32.dll", "MessageBoxIndirectA")) show(&box);
    else MessageBoxA(m_window, box.lpszText, box.lpszCaption, MB_OK | MB_ICONINFORMATION);
}

} // namespace updraft::win9x
