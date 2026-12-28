#include "MainWindow.h"

#include "AskDialog.h"
#include "Bar.h"
#include "ListLook.h"
#include "Look.h"
#include "NtSystem.h"
#include "PageRow.h"
#include "resource.h"
#include "SettingsDialog.h"
#include "SystemDll.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/legacy/Cli.h"

#include <algorithm>

namespace updraft::win9x
{

using legacy::Contents;
using legacy::View;

namespace
{

constexpr int kMostSaid = 80; // pixels: the list keeps its room
constexpr const char* kClass = UPDRAFT_WINDOW_CLASS;
static_assert(IDM_EXIT == UPDRAFT_WINDOW_EXIT);
constexpr UINT kTimer = 1;
constexpr UINT kTimerStep = 150;
constexpr UINT kHourly = 2;
constexpr UINT kHour = 60 * 60 * 1000;
constexpr UINT kLook = 3;
constexpr UINT kLookAgain = 3000;
constexpr UINT kLookSoon = 500;
constexpr UINT kTrayMessage = WM_APP + 1;

constexpr struct
{
    int id;
    Contents::Action action;
} kActions[] =
{
    { IDM_CHECK, Contents::Action::Check },
    { IDM_UPDATE, Contents::Action::UpdateAll },
    { IDM_INSTALL, Contents::Action::Install },
    { IDM_WINDOW, Contents::Action::NextWindow },
    { IDM_LATER, Contents::Action::AtTime },
    { IDM_SKIP, Contents::Action::Skip },
    { IDM_UNSKIP, Contents::Action::OfferAgain },
    { IDM_CHANNEL, Contents::Action::Channel },
    { IDM_AGAIN, Contents::Action::Reinstall },
    { IDM_BACK, Contents::Action::RollBack },
    { IDM_GET, Contents::Action::Get },
    { IDM_ASK, Contents::Action::Ask },
    { IDM_REMOVE, Contents::Action::Remove }
};

LPCSTR iconOf(View::Tone tone)
{
    if (tone == View::Tone::Danger)
    {
        return MAKEINTRESOURCEA(32513); // IDI_HAND, the red one
    }

    if (tone == View::Tone::Warning)
    {
        return MAKEINTRESOURCEA(32515); // IDI_EXCLAMATION
    }

    return MAKEINTRESOURCEA(32516); // IDI_ASTERISK
}

} // namespace

std::string MainWindow::programFolder()
{
    char path[MAX_PATH];
    const std::string text(path, GetModuleFileNameA(nullptr, path, sizeof path));
    return text.substr(0, text.rfind('\\'));
}

HWND MainWindow::list() const
{
    return m_tab == Tab::Software ? m_shelf.list() : item(IDC_LIST);
}

int MainWindow::run(HINSTANCE program, int show, bool inTray)
{
    if (const std::string why = NtSystem::wrongProgram(); !why.empty())
    {
        return MessageBoxA(nullptr, why.c_str(), "Updraft", MB_OK | MB_ICONERROR), 1;
    }

    if (const HWND open = FindWindowA(kClass, nullptr))
    {
        // one is enough: bring it forward
        if (inTray)
        {
            return 0;
        }

        ShowWindow(open, SW_RESTORE);
        SetForegroundWindow(open);
        return 0;
    }

    const auto controls = SystemDll::find<decltype(::InitCommonControls)>(
        "comctl32.dll", "InitCommonControls"); // from NT 3.51 and Win32s 1.3 on

    if (!controls)
    {
        return MessageBoxA(
                   nullptr,
                   (std::string("The window needs COMCTL32.DLL. Without it, ") + NtSystem::client() + " does the work.")
                       .c_str(),
                   "Updraft", MB_OK | MB_ICONSTOP),
               1;
    }

    controls();
    MainWindow window(programFolder());

    if (!window.create(program))
    {
        return 1;
    }

    if (!inTray || !window.m_tray.there())
    {
        ShowWindow(window.m_window, show);
    }

    SetTimer(window.m_window, kHourly, kHour, nullptr);
    window.m_quiet = true;
    window.start(Action::Check);
    const HACCEL keys = LoadAcceleratorsA(program, MAKEINTRESOURCEA(IDA_KEYS));
    MSG message;

    while (GetMessageA(&message, nullptr, 0, 0) > 0)
    {
        if (TranslateAcceleratorA(window.m_window, keys, &message) || IsDialogMessageA(window.m_window, &message))
        {
            continue;
        }

        TranslateMessage(&message);
        DispatchMessageA(&message);
    }

    return int(message.wParam);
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
    return RegisterClassA(&c) && CreateDialogParamA(program, Look::dialog(IDD_MAIN), nullptr, &MainWindow::received,
                                                    reinterpret_cast<LPARAM>(this));
}

INT_PTR CALLBACK MainWindow::received(HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_INITDIALOG)
    {
        reinterpret_cast<MainWindow*>(l)->m_window = window;
        SetWindowLongA(window, DWL_USER, l);
    }

    auto* self = reinterpret_cast<MainWindow*>(GetWindowLongA(window, DWL_USER));

    if (Look::colors(message))
    {
        return INT_PTR(Look::paper(HDC(w)));
    }

    return self && self->handle(message, w, l);
}

bool MainWindow::handle(UINT message, WPARAM w, LPARAM l)
{
    if (m_taskbar && message == m_taskbar)
    {
        return m_tray.add(m_window, kTrayMessage, LoadIconA(m_program, MAKEINTRESOURCEA(IDI_UPDRAFT))), true;
    }

    switch (message)
    {
    case WM_INITDIALOG:
        setUp();
        return false; // the focus is on the list already
    case WM_COMMAND:
        command(LOWORD(w), HIWORD(w));
        return true;
    case WM_DRAWITEM:
        return paint(*reinterpret_cast<const DRAWITEMSTRUCT*>(l));
    case WM_NOTIFY:
        return notified(*reinterpret_cast<const NMHDR*>(l));
    case WM_TIMER:
        if (w == kTimer)
        {
            return watch(), true;
        }

        if (w == kLook)
        {
            return look(), true;
        }

        if (m_contents.isBusy())
        {
            return true;
        }

        m_quiet = true;
        start(Action::Check);
        return true;
    case kTrayMessage:
        if (l == WM_LBUTTONUP)
        {
            open();
        }

        if (l == WM_RBUTTONUP)
        {
            trayMenu();
        }

        return true;
    case WM_CLOSE:
        close();
        return true;
    case WM_DESTROY:
        m_tray.remove();
        PostQuitMessage(0);
        return true;
    default:
        return false;
    }
}

// The bars are the program's before Windows 95 only.
bool MainWindow::paint(const DRAWITEMSTRUCT& item) const
{
    if (item.CtlType != ODT_STATIC)
    {
        return ListLook::paint(item);
    }

    const legacy::Bars& bars = m_contents.bars();
    Bar::paint(item, item.CtlID == IDC_PROGRESS_ALL ? bars.all() : bars.percent());
    return true;
}

RECT MainWindow::place(int id) const
{
    RECT rect;
    GetWindowRect(item(id), &rect);
    MapWindowPoints(nullptr, m_window, reinterpret_cast<POINT*>(&rect), 2);
    return rect;
}

void MainWindow::setUp()
{
    Look::sink(item(IDC_LIST));
    Look::sink(item(IDC_NOTES));
    Look::sink(item(IDC_SEEK));
    send(IDC_SEEK, EM_LIMITTEXT, 60);

    ListLook::flatten(item(IDC_LIST));
    PageRow::setUp(m_window);
    m_trayMenu = GetSubMenu(LoadMenuA(m_program, MAKEINTRESOURCEA(IDR_TRAY)), 0);

    if (const auto mark = SystemDll::find<decltype(::SetMenuDefaultItem)>("user32.dll", "SetMenuDefaultItem"))
    {
        mark(m_trayMenu, IDM_OPEN, FALSE);
    }

    m_taskbar = RegisterWindowMessageA("TaskbarCreated");
    m_tray.add(m_window, kTrayMessage, LoadIconA(m_program, MAKEINTRESOURCEA(IDI_UPDRAFT)));
    m_shelf.setUp(m_window);

    for (const int id : { IDC_DETAIL, IDC_TONE, IDC_TEXT, IDC_ACT, IDM_INSTALL })
    {
        m_home[id] = place(id);
    }

    const HMENU help = GetSubMenu(GetMenu(m_window), GetMenuItemCount(GetMenu(m_window)) - 1);
    m_subjects = GetSubMenu(help, 0);
    DeleteMenu(m_subjects, 0, MF_BYPOSITION);

    UINT number = IDM_SUBJECT;
    for (const std::string& s : Contents::subjects())
    {
        AppendMenuA(m_subjects, MF_STRING, number++, (s + "...").c_str());
    }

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
    if (m_tray.there())
    {
        ShowWindow(m_window, SW_HIDE);
    }
    else
    {
        DestroyWindow(m_window);
    }
}

void MainWindow::trayMenu()
{
    POINT at;
    GetCursorPos(&at);
    SetForegroundWindow(m_window); // else the menu stays when the person clicks elsewhere
    TrackPopupMenu(m_trayMenu, TPM_RIGHTBUTTON, at.x, at.y, 0, m_window, nullptr);
    PostMessageA(m_window, WM_NULL, 0, 0);
}

void MainWindow::showFilter(Contents::Filter filter)
{
    m_contents.filter(filter);
    const auto mark = SystemDll::find<decltype(::CheckMenuRadioItem)>("user32.dll", "CheckMenuRadioItem");

    if (mark)
    {
        mark(GetMenu(m_window), IDM_ALL, IDM_PROBLEMS, IDM_ALL + UINT(filter), MF_BYCOMMAND);
    }

    for (UINT id = IDM_ALL; !mark && id <= IDM_PROBLEMS; ++id)
    {
        CheckMenuItem(GetMenu(m_window), id, id == IDM_ALL + UINT(filter) ? MF_CHECKED : MF_UNCHECKED);
    }

    if (m_tab == Tab::History)
    {
        addRows();
    }
}

// The chosen entry of the history, or what is marked in the release notes.
void MainWindow::copy()
{
    for (const int id : { IDC_NOTES, IDC_SEEK })
    {
        if (GetFocus() == item(id))
        {
            send(id, WM_COPY);
            return;
        }
    }

    const std::string text = m_tab == Tab::History
                                 ? m_contents.copied(int(send(IDC_LIST, LVM_GETNEXTITEM, WPARAM(-1), LVNI_SELECTED)))
                                 : std::string();
    const HGLOBAL block = text.empty() ? nullptr : GlobalAlloc(GMEM_MOVEABLE, text.size() + 1);

    if (!block)
    {
        return;
    }

    text.copy(static_cast<char*>(GlobalLock(block)), text.size());
    static_cast<char*>(GlobalLock(block))[text.size()] = 0;
    GlobalUnlock(block);
    GlobalUnlock(block);
    const bool given = OpenClipboard(m_window) && EmptyClipboard() && SetClipboardData(CF_TEXT, block);
    CloseClipboard();

    if (!given)
    {
        GlobalFree(block);
    }
}

void MainWindow::command(int id, int what)
{
    if (const int page = PageRow::pageOf(id); page >= 0)
    {
        return openTab(page); // also what only took the focus: the button stays pressed by that
    }

    if (searchCommand(id, what))
    {
        return;
    }

    if (id == IDM_SHOW_ALL || id == IDM_ICONS || id == IDM_AS_LIST)
    {
        openTab(int(Tab::Software));
    }

    if (id == IDC_FIRST)
    {
        return perform(m_contents.mainButton(Tab::Software).action);
    }

    if ((m_tab == Tab::Software || id >= IDC_SHELF) && m_shelf.command(id, what))
    {
        return;
    }

    if (!actionCommand(id))
    {
        menuCommand(id);
    }
}

// The field, and the keys that mean something else while somebody searches.
bool MainWindow::searchCommand(int id, int what)
{
    if (id == IDC_SEEK)
    {
        what == EN_CHANGE ? seek() : setEnter(); // the others: it got the focus or lost it
        return true;
    }

    if (id == IDM_FIND)
    {
        find();
        return true;
    }

    // Escape empties the search first
    if (id == IDCANCEL && seeking() && !m_contents.sought(m_tab).empty())
    {
        SetDlgItemTextA(m_window, IDC_SEEK, "");
        return true;
    }

    if (id != IDOK || m_tab == Tab::Software)
    {
        return false;
    }

    if (send(IDC_LIST, LVM_GETITEMCOUNT) > 0)
    {
        SetFocus(list());
    }

    return true;
}

bool MainWindow::actionCommand(int id)
{
    if (id == IDC_ACT)
    {
        m_tab == Tab::Programs ? endProgram() : subjects();
        return true;
    }

    if (id >= IDM_SUBJECT && id < IDM_SUBJECT + int(Contents::subjects().size()))
    {
        askForHelp(id - IDM_SUBJECT);
        return true;
    }

    for (const auto& entry : kActions)
    {
        if (entry.id == id)
        {
            perform(entry.action);
            return true;
        }
    }

    if (id == IDM_PAUSE)
    {
        perform(m_contents.isPaused() ? Action::Resume : Action::Pause);
        return true;
    }

    return false;
}

void MainWindow::menuCommand(int id)
{
    if (id >= IDM_ALL && id <= IDM_PROBLEMS)
    {
        return showFilter(Contents::Filter(id - IDM_ALL));
    }

    if (id == IDM_COPY)
    {
        return copy();
    }

    if (id == IDM_OPEN)
    {
        return open();
    }

    if (id == IDM_EXIT)
    {
        DestroyWindow(m_window);
    }

    if (id == IDM_NEXT_TAB)
    {
        openTab((int(m_tab) + 1) % Contents::kTabs);
    }

    if (id == IDM_LAST_TAB)
    {
        openTab((int(m_tab) + Contents::kTabs - 1) % Contents::kTabs);
    }

    if (id == IDM_SETTINGS)
    {
        settings();
    }

    if (id == IDM_ABOUT)
    {
        about();
    }

    if (id == IDCANCEL)
    {
        close(); // Close and Escape
    }
}

bool MainWindow::notified(const NMHDR& what)
{
    if (what.idFrom == IDC_TABS && what.code == TCN_SELCHANGE)
    {
        openTab(int(send(IDC_TABS, TCM_GETCURSEL)));
    }

    if (m_shelf.notified(what))
    {
        showState();
    }

    if (what.idFrom == IDC_LIST)
    {
        ListLook::notified(what);
    }

    if (what.idFrom != IDC_LIST || m_filling || (m_tab != Tab::Updates && m_tab != Tab::Programs))
    {
        return false;
    }

    const auto& row = reinterpret_cast<const NMLISTVIEW&>(what);
    if (what.code == LVN_ITEMCHANGED && (row.uNewState & LVIS_SELECTED))
    {
        m_tab == Tab::Programs ? m_contents.running().choose(row.iItem) : m_contents.select(row.iItem);
        showDetail();
        showState();
    }

    return false;
}

void MainWindow::seek()
{
    if (m_filling)
    {
        return;
    }

    char text[64];
    m_contents.seek(m_tab, std::string(text, GetDlgItemTextA(m_window, IDC_SEEK, text, sizeof text)));

    if (m_tab == Tab::Software)
    {
        return m_shelf.fill();
    }

    addRows();
    showDetail();
    showState();
    setEnter();
}

void MainWindow::find()
{
    if (!Contents::canSeek(m_tab))
    {
        openTab(int(Tab::Software));
    }

    SendMessageA(m_window, WM_NEXTDLGCTL, WPARAM(item(IDC_SEEK)), TRUE);
}

// There is no button IDOK: Enter must not install what nobody looks at, nor everything when only what was found shows.
void MainWindow::setEnter()
{
    SendMessageA(m_window, DM_SETDEFID,
                 m_tab == Tab::Software || seeking() || !m_contents.sought(m_tab).empty() ? IDOK : IDM_UPDATE, 0);
}

// The list has the whole tab, except below the search and above what is said about a product.
void MainWindow::openTab(int tab)
{
    m_tab = Tab(tab);
    const HWND before = GetFocus(); // hidden, it would lose the focus to any button
    PageRow::show(m_window, tab);
    const bool seeks = Contents::canSeek(m_tab);
    m_filling = true;
    arrange();
    addColumns();
    SetDlgItemTextA(m_window, IDC_SEEK, m_contents.sought(m_tab).c_str());
    m_filling = false;
    addRows();
    show(IDM_INSTALL, m_tab == Tab::Updates);

    for (const int id : { IDC_SEEK_LABEL, IDC_SEEK })
    {
        show(id, seeks);
    }

    show(IDC_LIST, m_tab != Tab::Software);
    m_shelf.show(m_tab == Tab::Software);
    showDetail();
    showState();
    KillTimer(m_window, kLook);

    if (m_tab == Tab::Programs)
    {
        look();
    }

    if (before && !IsWindowVisible(before))
    {
        SetFocus(list());
    }

    setEnter();
}

void MainWindow::fitList()
{
    const LRESULT chosen = send(IDC_LIST, LVM_GETNEXTITEM, WPARAM(-1), LVNI_SELECTED);
    if (chosen >= 0)
    {
        send(IDC_LIST, LVM_ENSUREVISIBLE, WPARAM(chosen), FALSE);
    }

    ListLook::stretch(item(IDC_LIST), int(Contents::columns(m_tab).size()));
}

// What is said has a box below the list, as high as it needs, with the notes of a product that has some and a picture
// where that means something. With nothing to say there is no box, only the button if there is one. The rest is the
// list's.
void MainWindow::arrange()
{
    const Contents::Detail said = m_contents.detail(m_tab == Tab::Software ? Tab::Updates : m_tab);
    const bool plain = said.tone == View::Tone::Neutral;
    const bool updates = m_tab == Tab::Updates;
    const bool box = updates || m_tab == Tab::Programs || (m_tab == Tab::Computer && (!plain || !said.text.empty()));
    const bool picture = box && (updates || !plain);
    show(IDC_DETAIL, box);
    show(IDC_TEXT, box);
    show(IDC_TONE, picture);

    if (m_tab == Tab::Software)
    {
        return;
    }

    const RECT all = m_home[IDC_DETAIL];
    const RECT act = m_home[IDC_ACT];
    RECT words = m_home[IDC_TEXT];

    if (!picture)
    {
        words.left = m_home[IDC_TONE].left;
    }

    const int gap = 6;
    const int high = int(std::max(act.bottom - act.top, picture ? m_home[IDC_TONE].bottom - m_home[IDC_TONE].top : 0L));
    const int inside = std::max(high, std::min(needed(said.text, words.right - words.left), kMostSaid));
    const int below = updates && m_contents.hasNotes() ? int(all.bottom - place(IDC_NOTES).top) + gap : 2 * gap;
    const int top = int(all.bottom) - below - inside - int(words.top - all.top);
    const int down = top - int(all.top);
    put(IDC_DETAIL, { all.left, top, all.right, all.bottom });
    put(IDC_TEXT, { words.left, words.top + down, words.right, words.top + down + inside });

    for (const int id : { IDC_TONE, IDM_INSTALL })
    {
        put(id, { m_home[id].left, m_home[id].top + down, m_home[id].right, m_home[id].bottom + down });
    }

    const int aside = box ? 0 : int(all.right - act.right);
    const int lower = box ? down : int(all.bottom - act.bottom);
    put(IDC_ACT, { act.left + aside, act.top + lower, act.right + aside, act.bottom + lower });

    const bool button = m_tab == Tab::Computer && !m_contents.mainButton(m_tab).title.empty();
    const RECT rows = place(IDC_LIST);
    if (!put(IDC_LIST,
    {
        rows.left, place(Contents::canSeek(m_tab) ? IDC_SHELF : IDC_SEEK).top, rows.right,
        box      ? top - gap
        : button ? place(IDC_ACT).top - gap
                 : all.bottom
    }))
    {
        return;
    }

    fitList();
}

// How high it is with lines of that width.
int MainWindow::needed(const std::string& text, long width) const
{
    RECT rect = { 0, 0, width, 0 };
    const HWND field = item(IDC_TEXT);
    const HDC on = GetDC(field);
    const HGDIOBJ before = SelectObject(on, reinterpret_cast<HGDIOBJ>(send(IDC_TEXT, WM_GETFONT)));
    DrawTextA(on, text.c_str(), -1, &rect, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(on, before);
    ReleaseDC(field, on);
    return int(rect.bottom);
}

// Moves it there; false: that is where it was.
bool MainWindow::put(int id, const RECT& at) const
{
    const RECT now = place(id);
    if (EqualRect(&now, &at))
    {
        return false;
    }

    return MoveWindow(item(id), at.left, at.top, at.right - at.left, at.bottom - at.top, TRUE);
}

void MainWindow::look()
{
    m_contents.look(m_programs);

    if (m_tab == Tab::Programs)
    {
        addRows();
        showDetail();
        showState();
    }

    m_tab == Tab::Programs ? SetTimer(m_window, kLook, kLookAgain, nullptr) : UINT_PTR(KillTimer(m_window, kLook));
}

void MainWindow::endProgram()
{
    const auto question = m_contents.question(Action::End, base::Time::now());
    std::string answer;
    if (!question || !AskDialog::ask(m_window, m_program, Action::End, *question, &answer))
    {
        return;
    }

    const HCURSOR before =
        SetCursor(LoadCursorA(nullptr, reinterpret_cast<LPCSTR>(IDC_WAIT))); // a service takes a while
    m_contents.endProgram(m_programs);
    SetCursor(before);
    showDetail();
    showState();
    SetTimer(m_window, kLook, kLookSoon, nullptr);
}

void MainWindow::subjects()
{
    const RECT at = place(IDC_ACT);
    POINT corner = { at.left, at.bottom };
    ClientToScreen(m_window, &corner);
    TrackPopupMenu(m_subjects, TPM_LEFTALIGN, corner.x, corner.y, 0, m_window, nullptr);
}

void MainWindow::askForHelp(int subject)
{
    m_contents.about(subject);
    perform(Action::Help);
}

void MainWindow::text(int id, const std::string& text) const
{
    std::string now(text.size() + 2, 0);
    now.resize(std::size_t(GetDlgItemTextA(m_window, id, now.data(), int(now.size()))));

    if (now != text)
    {
        SetDlgItemTextA(m_window, id, text.c_str());
    }
}

void MainWindow::addColumns()
{
    m_rows.clear();
    send(IDC_LIST, LVM_DELETEALLITEMS);

    while (send(IDC_LIST, LVM_DELETECOLUMN))
    {
    }

    int n = 0;
    for (const Contents::Column& c : Contents::columns(m_tab))
    {
        LVCOLUMNA column = {};
        column.mask = LVCF_TEXT | LVCF_SUBITEM;
        column.pszText = const_cast<char*>(c.title);
        column.iSubItem = n;
        send(IDC_LIST, LVM_INSERTCOLUMNA, WPARAM(n++), reinterpret_cast<LPARAM>(&column));
    }
}

void MainWindow::addRows()
{
    if (m_tab == Tab::Software)
    {
        return; // on its own list
    }

    std::vector<Contents::Row> rows = m_contents.rows(m_tab);
    m_filling = true;

    if (m_tab == Tab::Programs && changeRows(rows))
    {
        m_rows = std::move(rows);
        m_filling = false;
        return;
    }

    std::vector<int> percents;

    for (const Contents::Column& c : Contents::columns(m_tab))
    {
        percents.push_back(c.percent);
    }

    ListLook::columns(item(IDC_LIST), percents);
    send(IDC_LIST, WM_SETREDRAW, FALSE);
    send(IDC_LIST, LVM_DELETEALLITEMS);
    int n = 0;

    for (const Contents::Row& row : rows)
    {
        LVITEMA cell = {};
        cell.iItem = n++;

        for (const std::string& text : row)
        {
            cell.mask = LVIF_TEXT;
            cell.pszText = const_cast<char*>(text.c_str());
            send(IDC_LIST, cell.iSubItem == 0 ? LVM_INSERTITEMA : LVM_SETITEMA, 0, reinterpret_cast<LPARAM>(&cell));
            ++cell.iSubItem;
        }
    }

    LVITEMA chosen = {};
    chosen.state = chosen.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
    const int row = m_tab == Tab::Updates ? m_contents.row() : m_tab == Tab::Programs ? m_contents.running().row() : 0;

    if (row < n && row >= 0)
    {
        send(IDC_LIST, LVM_SETITEMSTATE, WPARAM(row), reinterpret_cast<LPARAM>(&chosen));
    }

    if (row < n && row >= 0)
    {
        send(IDC_LIST, LVM_ENSUREVISIBLE, WPARAM(row), FALSE);
    }

    send(IDC_LIST, WM_SETREDRAW, TRUE);
    ListLook::stretch(item(IDC_LIST), int(percents.size()));
    InvalidateRect(item(IDC_LIST), nullptr, TRUE);
    m_rows = std::move(rows);
    m_filling = false;
}

bool MainWindow::changeRows(const std::vector<Contents::Row>& rows)
{
    const auto names = [](const std::vector<Contents::Row>& all)
    {
        std::vector<std::string> out;

        for (const auto& row : all)
        {
            out.push_back(row[0]);
        }

        return out;
    };

    if (rows.empty() || names(rows) != names(m_rows))
    {
        return false; // others came or went
    }

    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        changeRow(i, rows[i]);
    }

    return true;
}

void MainWindow::changeRow(std::size_t number, const Contents::Row& row)
{
    for (std::size_t n = 1; n < row.size(); ++n)
    {
        LVITEMA cell = {};
        cell.iSubItem = int(n);
        cell.pszText = const_cast<char*>(row[n].c_str());

        if (row[n] != m_rows[number][n])
        {
            send(IDC_LIST, LVM_SETITEMTEXTA, WPARAM(number), reinterpret_cast<LPARAM>(&cell));
        }
    }
}

void MainWindow::showDetail()
{
    arrange();

    if (m_tab == Tab::Software)
    {
        m_shelf.showChosen();
    }

    const Contents::Detail detail = m_contents.detail(m_tab == Tab::Software ? Tab::Updates : m_tab);
    text(IDC_DETAIL, base::Text::replaceAll(detail.title, "&", "&&"));
    text(IDC_TEXT, detail.text);
    SetDlgItemTextA(m_window, IDC_NOTES, base::Text::replaceAll(detail.notes, "\n", "\r\n").c_str());
    send(IDC_TONE, STM_SETICON, reinterpret_cast<WPARAM>(LoadIconA(nullptr, iconOf(detail.tone))));
    show(IDC_NOTES, m_tab == Tab::Updates && !detail.notes.empty());
}

void MainWindow::showState()
{
    if (m_tab == Tab::Software)
    {
        m_shelf.showChosen();
    }

    const std::string status = m_contents.status();
    const std::string place = m_contents.place();
    text(IDC_STATUS, status);
    text(IDC_PLACE, place);
    show(IDC_PLACE, !m_contents.isBusy()); // the bars lie there
    show(IDC_PROGRESS, m_contents.isBusy());
    show(IDC_PROGRESS_ALL, m_contents.isBusy() && m_contents.bars().several());
    m_tray.say(status);

    for (const HMENU menu : { GetMenu(m_window), m_trayMenu })
    {
        CheckMenuItem(menu, IDM_PAUSE, m_contents.isPaused() ? MF_CHECKED : MF_UNCHECKED);
        EnableMenuItem(menu, IDM_PAUSE, m_contents.isBusy() ? MF_GRAYED : MF_ENABLED);

        for (const auto& a : kActions)
        {
            EnableMenuItem(menu, UINT(a.id), m_contents.can(a.action) ? MF_ENABLED : MF_GRAYED);
        }
    }

    const bool helps = m_contents.can(Action::Help);
    for (int i = 0; i < GetMenuItemCount(m_subjects); ++i)
    {
        EnableMenuItem(m_subjects, UINT(i), MF_BYPOSITION | (helps ? MF_ENABLED : MF_GRAYED));
    }

    const Contents::Button act = m_contents.mainButton(m_tab);
    const bool can = hasButton() && m_contents.can(act.action);

    if (hasButton())
    {
        text(IDC_ACT, act.title);
    }

    if (!can && GetFocus() == item(IDC_ACT))
    {
        SendMessageA(m_window, WM_NEXTDLGCTL, WPARAM(list()), TRUE);
    }

    EnableWindow(item(IDC_ACT), can);
    show(IDC_ACT, hasButton() && !act.title.empty());

    for (const auto& a : kActions)
    {
        if (!item(a.id) || a.id == IDM_REMOVE)
        {
            continue; // only in the menu, or the shelf's
        }

        const bool can = m_contents.can(a.action);

        if (!can && GetFocus() == item(a.id))
        {
            SendMessageA(m_window, WM_NEXTDLGCTL, WPARAM(list()), TRUE); // a resting button would swallow every key
        }

        EnableWindow(item(a.id), can);
    }
}

void MainWindow::reload()
{
    m_contents.read(m_client.file("status.ini"));
    m_contents.onlyLooks(m_client.mayWork() ? "" : "Only an administrator can ask for help here.");
    m_shelf.read();
    addRows();
    showDetail();
    showState();
}

void MainWindow::perform(Action action)
{
    if (!m_contents.can(action))
    {
        return;
    }

    std::string answer;
    const auto question = m_contents.question(action, base::Time::now());
    if (!question || AskDialog::ask(m_window, m_program, action, *question, &answer))
    {
        start(action, answer);
    }
}

void MainWindow::start(Action action, const std::string& answer)
{
    if (!m_contents.can(action))
    {
        return; // something may have started while the question was open
    }

    const Contents::Task task = m_contents.task(action, answer);

    std::string why;
    if (!m_client.start(legacy::Cli::commandLine(task.arguments), &why))
    {
        return say(why, MB_ICONERROR);
    }

    m_contents.busy(task.saying);
    send(IDC_PROGRESS, PBM_SETPOS);
    showState();
    SetTimer(m_window, kTimer, kTimerStep, nullptr);
}

void MainWindow::showProgress()
{
    if (m_contents.readProgress(m_client.file("progress.ini")))
    {
        const std::string status = m_contents.status();
        text(IDC_STATUS, status);
        m_tray.say(status);
    }

    const legacy::Bars& bars = m_contents.bars();

    if (Look::old())
    {
        InvalidateRect(item(IDC_PROGRESS), nullptr, FALSE);
        InvalidateRect(item(IDC_PROGRESS_ALL), nullptr, FALSE);
    }
    else if (bars.percent() >= 0)
    {
        send(IDC_PROGRESS, PBM_SETPOS, WPARAM(bars.percent()));
    }
    else
    {
        send(IDC_PROGRESS, PBM_STEPIT); // starts again at the end: how long it takes is not known
    }

    send(IDC_PROGRESS_ALL, PBM_SETPOS, WPARAM(bars.all()));
    show(IDC_PROGRESS_ALL, m_contents.isBusy() && bars.several());
}

void MainWindow::watch()
{
    unsigned long code = 0;

    if (!m_client.ended(&code))
    {
        return showProgress();
    }

    KillTimer(m_window, kTimer);
    m_contents.busy("");
    reload();

    const std::string why = legacy::Cli::explain(int(code));
    const bool expected =
        m_quiet && (code == legacy::Cli::NoAccess || code == legacy::Cli::Busy || !IsWindowVisible(m_window));
    if (!why.empty() && !expected)
    {
        say(why, MB_ICONINFORMATION);
    }

    m_quiet = false;
    const int ready = m_contents.ready();

    if (ready > m_ready && !IsWindowVisible(m_window))
    {
        m_tray.balloon(ready == 1 ? "An update is ready" : std::to_string(ready) + " updates are ready");
    }

    m_ready = ready;
}

void MainWindow::settings()
{
    SettingsDialog::open(m_window, m_program, m_folder);

    if (!m_contents.isBusy())
    {
        reload(); // saving them checks as well
    }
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

    if (const auto show = SystemDll::find<decltype(::MessageBoxIndirectA)>("user32.dll", "MessageBoxIndirectA"))
    {
        show(&box);
    }
    else
    {
        MessageBoxA(m_window, box.lpszText, box.lpszCaption, MB_OK | MB_ICONINFORMATION);
    }
}

} // namespace updraft::win9x
