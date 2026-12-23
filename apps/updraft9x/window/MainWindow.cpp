#include "MainWindow.h"

#include "resource.h"
#include "updraft/base/Text.h"
#include "updraft/lite/Cli.h"

namespace updraft::win9x {

using lite::Contents;
using lite::View;

namespace {

constexpr const char *kClass = "UpdraftWindow";
constexpr UINT kTimer = 1, kTimerStep = 150;
constexpr struct { int id; Contents::Action action; } kActions[] = {
    {IDM_CHECK, Contents::Action::Check}, {IDM_UPDATE, Contents::Action::UpdateAll}, {IDM_INSTALL, Contents::Action::Install}};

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

int MainWindow::run(HINSTANCE program, int show)
{
    if (const HWND open = FindWindowA(kClass, nullptr)) {   // one is enough: bring it forward
        ShowWindow(open, SW_RESTORE);
        SetForegroundWindow(open);
        return 0;
    }
    MainWindow w(programFolder());
    if (!w.create(program)) return 1;
    ShowWindow(w.m_window, show);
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
    InitCommonControls();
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
    return self && self->handle(message, w, l);
}

bool MainWindow::handle(UINT message, WPARAM w, LPARAM l)
{
    switch (message) {
    case WM_INITDIALOG: setUp(); return false;   // the focus is on the list already
    case WM_COMMAND: command(LOWORD(w)); return true;
    case WM_NOTIFY: return notified(*reinterpret_cast<const NMHDR *>(l));
    case WM_TIMER: watch(); return true;
    case WM_CLOSE: DestroyWindow(m_window); return true;
    case WM_DESTROY: PostQuitMessage(0); return true;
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
    addColumns();
    reload();
    SetFocus(item(IDC_LIST));
}

void MainWindow::command(int id)
{
    for (const auto &a : kActions)
        if (a.id == id) return start(a.action);
    if (id == IDM_NEXT_TAB) openTab((int(m_tab) + 1) % Contents::kTabs);
    if (id == IDM_LAST_TAB) openTab((int(m_tab) + Contents::kTabs - 1) % Contents::kTabs);
    if (id == IDM_ABOUT) about();
    if (id == IDCANCEL) DestroyWindow(m_window);   // Close, Exit and Escape
}

bool MainWindow::notified(const NMHDR &what)
{
    if (what.idFrom == IDC_TABS && what.code == TCN_SELCHANGE) openTab(int(send(IDC_TABS, TCM_GETCURSEL)));
    if (what.idFrom != IDC_LIST || m_filling || m_tab != Tab::Software) return false;
    const auto &row = reinterpret_cast<const NMLISTVIEW &>(what);
    if (what.code == LVN_ITEMCHANGED && (row.uNewState & LVIS_SELECTED)) {
        m_contents.select(row.iItem);
        showDetail();
        showState();
    }
    return false;
}

// The list has the whole tab, except above what is said about a product.
void MainWindow::openTab(int tab)
{
    m_tab = Tab(tab);
    send(IDC_TABS, TCM_SETCURSEL, WPARAM(tab));
    const RECT list = place(IDC_LIST), detail = place(IDC_DETAIL);
    const int gap = 6, bottom = m_tab == Tab::Software ? detail.top - gap : detail.bottom;
    m_filling = true;
    MoveWindow(item(IDC_LIST), list.left, list.top, list.right - list.left, bottom - list.top, TRUE);
    addColumns();
    m_filling = false;
    addRows();
    for (const int id : {IDC_DETAIL, IDC_TONE, IDC_TEXT, IDM_INSTALL}) show(id, m_tab == Tab::Software);
    showDetail();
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
    const int row = m_tab == Tab::Software ? m_contents.row() : 0;
    if (row < n) send(IDC_LIST, LVM_SETITEMSTATE, WPARAM(row), reinterpret_cast<LPARAM>(&chosen));
    if (row < n) send(IDC_LIST, LVM_ENSUREVISIBLE, WPARAM(row), FALSE);
    send(IDC_LIST, WM_SETREDRAW, TRUE);
    InvalidateRect(item(IDC_LIST), nullptr, TRUE);
    m_filling = false;
}

void MainWindow::showDetail()
{
    const Contents::Detail detail = m_contents.detail();
    SetDlgItemTextA(m_window, IDC_DETAIL, base::Text::replaceAll(detail.title, "&", "&&").c_str());
    SetDlgItemTextA(m_window, IDC_TEXT, detail.text.c_str());
    SetDlgItemTextA(m_window, IDC_NOTES, base::Text::replaceAll(detail.notes, "\n", "\r\n").c_str());
    send(IDC_TONE, STM_SETICON, reinterpret_cast<WPARAM>(LoadIconA(nullptr, iconOf(detail.tone))));
    show(IDC_NOTES, m_tab == Tab::Software && !detail.notes.empty());
}

void MainWindow::showState()
{
    const std::string status = m_contents.status(), place = m_contents.place();
    send(IDC_STATUS, SB_SETTEXTA, 0, reinterpret_cast<LPARAM>(status.c_str()));
    send(IDC_STATUS, SB_SETTEXTA, 1, reinterpret_cast<LPARAM>(place.c_str()));
    show(IDC_PROGRESS, m_contents.isBusy());
    for (const auto &a : kActions) {
        const bool can = m_contents.can(a.action);
        if (!can && GetFocus() == item(a.id)) SendMessageA(m_window, WM_NEXTDLGCTL, WPARAM(item(IDC_LIST)), TRUE);   // a resting button would swallow every key
        EnableWindow(item(a.id), can);
        EnableMenuItem(GetMenu(m_window), UINT(a.id), can ? MF_ENABLED : MF_GRAYED);
    }
}

void MainWindow::reload()
{
    m_contents.read(m_client.file("status.ini"));
    addRows();
    showDetail();
    showState();
}

void MainWindow::start(Action action)
{
    if (!m_contents.can(action)) return;
    const Contents::Task task = m_contents.task(action);
    std::string arguments, why;
    for (const std::string &a : task.arguments) arguments += (arguments.empty() ? "" : " ") + a;   // a name has no spaces or quotes
    if (!m_client.start(arguments, &why)) return say(why, MB_ICONERROR);
    m_contents.busy(task.saying);
    send(IDC_PROGRESS, PBM_SETPOS);
    showState();
    SetTimer(m_window, kTimer, kTimerStep, nullptr);
}

void MainWindow::watch()
{
    unsigned long code = 0;
    send(IDC_PROGRESS, PBM_STEPIT);   // starts again at the end: how long it takes is not known
    if (!m_client.ended(&code)) return;
    KillTimer(m_window, kTimer);
    m_contents.busy("");
    reload();
    const std::string why = lite::Cli::explain(int(code));
    if (!why.empty() && !(m_quiet && code == lite::Cli::NoAccess)) say(why, MB_ICONINFORMATION);
    m_quiet = false;
}

void MainWindow::about() const
{
    MSGBOXPARAMSA box = {};
    box.cbSize = sizeof box;
    box.hwndOwner = m_window;
    box.hInstance = m_program;
    box.lpszCaption = "About Updraft";
    box.lpszText = "Updraft " UPDRAFT_VERSION "\nfor Windows 95 to 7";
    box.dwStyle = MB_OK | MB_USERICON;
    box.lpszIcon = MAKEINTRESOURCEA(IDI_UPDRAFT);
    MessageBoxIndirectA(&box);
}

} // namespace updraft::win9x
