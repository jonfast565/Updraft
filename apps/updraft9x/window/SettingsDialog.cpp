#include "SettingsDialog.h"

#include "AskDialog.h"
#include "ListLook.h"
#include "Look.h"
#include "NtSystem.h"
#include "SystemDll.h"
#include "WinServices.h"
#include "resource.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/OwnFile.h"

#include <commdlg.h>

#include <cstdio>

namespace updraft::win9x
{

using legacy::OwnFile;
using Control = legacy::SettingsBook::Control;

namespace
{

constexpr UINT kTimer = 1;
constexpr UINT kTimerStep = 150;
constexpr int kMostTyped = 1000;
// as in window.rc
constexpr long kEdge = 8;
constexpr long kFieldTop = 136;
constexpr long kSaidTop = 153;
constexpr long kSaidHigh = 17;
constexpr long kListTop = 24;
constexpr long kListHigh = 106;
constexpr long kWhole = 364;
constexpr long kActLeft = 290;
constexpr long kActWide = 82;
constexpr long kActHigh = 14;
const std::vector<int> kWidths[2] =
{
    {
        46,
        34,
        20
    },
    {
        42,
        58,
        0
    }
}; // of the columns in percent: of the first list, and of those that open in it

}

SettingsDialog::SettingsDialog(HINSTANCE program, const std::string& folder)
    : m_program(program),
      m_folder(folder),
      m_client(folder)
{
    m_book.know("self_service.services", WinServices::names());
    m_book.onlyLooks(m_client.mayWork() ? "" : "Only an administrator can change settings.");
    m_book.read(m_client.file(OwnFile::kShown));
}

void SettingsDialog::open(HWND owner, HINSTANCE program, const std::string& folder)
{
    SettingsDialog dialog(program, folder);
    DialogBoxParamA(program, Look::dialog(IDD_SETTINGS), owner, &SettingsDialog::received,
                    reinterpret_cast<LPARAM>(&dialog));
}

INT_PTR CALLBACK SettingsDialog::received(HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_INITDIALOG)
    {
        SetWindowLongA(window, DWL_USER, l);
        reinterpret_cast<SettingsDialog*>(l)->m_window = window;
        reinterpret_cast<SettingsDialog*>(l)->setUp();
        return FALSE; // the focus is on the list
    }

    auto* self = reinterpret_cast<SettingsDialog*>(GetWindowLongA(window, DWL_USER));

    if (Look::colors(message))
    {
        return INT_PTR(Look::paper(HDC(w)));
    }

    if (!self)
    {
        return FALSE;
    }

    if (message == WM_DRAWITEM)
    {
        return ListLook::paint(*reinterpret_cast<const DRAWITEMSTRUCT*>(l));
    }

    if (message == WM_NOTIFY)
    {
        return self->notified(*reinterpret_cast<const NMHDR*>(l));
    }

    if (message == WM_TIMER)
    {
        return self->watch(), TRUE;
    }

    if (message != WM_COMMAND)
    {
        return FALSE;
    }

    if (!self->m_filling)
    {
        self->command(LOWORD(w), HIWORD(w));
    }

    return TRUE;
}

void SettingsDialog::setUp()
{
    for (const int id : { IDC_SETTINGS, IDC_TYPED, IDC_SECRET })
    {
        Look::sink(item(id));
    }

    for (const int id : { IDC_TYPED, IDC_SECRET })
    {
        send(id, EM_LIMITTEXT, kMostTyped);
    }

    ListLook::flatten(item(IDC_SETTINGS));

    int n = 0;
    for (const char* title : { "Setting", "Value", "From" })
    {
        LVCOLUMNA column = {};
        column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        column.cx = 50;
        column.pszText = const_cast<char*>(title);
        column.iSubItem = n;
        send(IDC_SETTINGS, LVM_INSERTCOLUMNA, WPARAM(n++), reinterpret_cast<LPARAM>(&column));
    }

    showAll();
    SetFocus(item(IDC_SETTINGS));
}

void SettingsDialog::command(int id, int what)
{
    if (id == IDC_TYPED || id == IDC_SECRET)
    {
        if (what != EN_CHANGE)
        {
            return;
        }

        m_book.type(typed(id));
        showLines();
        showButtons();
        return showSaid();
    }

    if (id == IDC_VIEW && what == CBN_SELCHANGE)
    {
        return m_book.setView(int(send(IDC_VIEW, CB_GETCURSEL))), showAll();
    }

    if (id == IDC_CHOICE && what == CBN_SELCHANGE)
    {
        return m_book.pick(int(send(IDC_CHOICE, CB_GETCURSEL))), showAll();
    }

    if (id == IDC_CHECK)
    {
        return m_book.check(send(IDC_CHECK, BM_GETCHECK) == BST_CHECKED), showAll();
    }

    const auto all = m_book.buttons();
    if (id >= IDC_DO && id < IDC_DO + int(all.size()))
    {
        return press(all[std::size_t(id - IDC_DO)].what);
    }

    if (id == IDC_DISCARD)
    {
        return press(Do::Discard);
    }

    if (id == IDC_JOIN)
    {
        return join();
    }

    if (id == IDOK)
    {
        return enter();
    }

    if (id == IDCANCEL)
    {
        leave();
    }
}

bool SettingsDialog::notified(const NMHDR& what)
{
    if (what.idFrom == IDC_SETTINGS)
    {
        ListLook::notified(what);
    }

    if (what.idFrom != IDC_SETTINGS || m_filling)
    {
        return false;
    }

    if (what.code == UINT(NM_DBLCLK))
    {
        openOrTick();
    }

    if (what.code == UINT(LVN_KEYDOWN) && reinterpret_cast<const NMLVKEYDOWN&>(what).wVKey == VK_SPACE)
    {
        openOrTick();
    }

    const auto& row = reinterpret_cast<const NMLISTVIEW&>(what);

    if (what.code != UINT(LVN_ITEMCHANGED) || !(row.uNewState & LVIS_SELECTED) || row.iItem == m_book.chosen())
    {
        return false;
    }

    m_book.choose(row.iItem);
    showAll();
    return false;
}

void SettingsDialog::press(Do what)
{
    m_book.press(what);
    showAll();
}

void SettingsDialog::openOrTick()
{
    const auto field = m_book.field();

    if (field.control == Control::Check && field.can)
    {
        return m_book.check(!field.on), showAll();
    }

    if (field.control == Control::Nothing)
    {
        press(Do::Open);
    }
    else
    {
        SendMessageA(m_window, WM_NEXTDLGCTL,
                     WPARAM(item(field.control == Control::Choice ? IDC_CHOICE
                                 : field.secret                   ? IDC_SECRET
                                                                  : IDC_TYPED)),
                     TRUE);
    }
}

void SettingsDialog::enter()
{
    for (const auto& b : m_book.buttons())
    {
        if (b.what == Do::Add && b.can && GetFocus() == item(IDC_TYPED))
        {
            return press(Do::Add); // the name just typed
        }
    }

    if (!m_book.first())
    {
        return press(Do::Done);
    }

    for (const auto& b : m_book.foot())
    {
        if (b.what == Do::Save && b.can)
        {
            return start("settings", m_book.changes());
        }
    }
}

void SettingsDialog::leave()
{
    if (m_client.running())
    {
        return;
    }

    if (!m_book.first())
    {
        const auto all = m_book.foot();
        return press(all.back().what); // Cancel, or Done where there is only that
    }

    const int n = m_book.waiting();
    if (n > 0 &&
        !askFirst("Settings", n == 1 ? "One change is not saved." : std::to_string(n) + " changes are not saved.",
                  "Discard"))
    {
        return;
    }

    EndDialog(m_window, IDCANCEL);
}

bool SettingsDialog::askFirst(const std::string& title, const std::string& text, const std::string& button) const
{
    std::string none;
    return AskDialog::ask(m_window, m_program, legacy::Contents::Action::Check, { title, text, button, {} }, &none);
}

void SettingsDialog::join()
{
    const auto choose = SystemDll::find<decltype(::GetOpenFileNameA)>("comdlg32.dll", "GetOpenFileNameA");
    char path[MAX_PATH] = "";
    OPENFILENAMEA how = {};
    how.lStructSize = OPENFILENAME_SIZE_VERSION_400A; // the only one before Windows 2000
    how.hwndOwner = m_window;
    how.lpstrFilter = "Settings of a fleet\0*.jsn;*.jso;*.json\0All files\0*.*\0";
    how.lpstrFile = path;
    how.nMaxFile = sizeof path;
    how.lpstrTitle = "Join a Fleet";
    how.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_EXPLORER;

    if (!choose || !choose(&how))
    {
        return;
    }

    const std::string file = ClientProcess::read(path);
    const auto joining = m_book.joining(file);

    if (!joining.problem.empty())
    {
        return void(MessageBoxA(m_window, joining.problem.c_str(), "Join a Fleet", MB_OK | MB_ICONINFORMATION));
    }

    if (askFirst("Join a Fleet", joining.question, "Join"))
    {
        start("join", file);
    }
}

std::string SettingsDialog::give(const std::string& text) const
{
    const std::string path = m_folder + "\\" + OwnFile::kChanges;

    const HANDLE made = NtSystem::createPrivate(path); // a password may be in it
    if (made != INVALID_HANDLE_VALUE)
    {
        CloseHandle(made); // opening it to write keeps its permissions
    }

    std::FILE* file = std::fopen(path.c_str(), "wb");

    if (!file)
    {
        return "Cannot write " + path;
    }

    const bool all = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    if (std::fclose(file) == 0 && all)
    {
        return {};
    }

    std::remove(path.c_str());
    return "Cannot write " + path;
}

void SettingsDialog::start(const char* verb, const std::string& text)
{
    std::string why = give(text);

    const std::string file = m_folder + "\\" + OwnFile::kChanges;
    if (why.empty() && !m_client.start(legacy::Cli::commandLine({ verb, file, base::Crypto::sha256Hex(text) }), &why))
    {
        std::remove(file.c_str());
    }

    if (why.empty())
    {
        m_book.busy(true);
        SetTimer(m_window, kTimer, kTimerStep, nullptr);
    }
    else
    {
        m_book.failed(why);
    }

    showAll();
}

void SettingsDialog::watch()
{
    unsigned long code = 0;

    if (!m_client.ended(&code))
    {
        return;
    }

    KillTimer(m_window, kTimer);
    std::remove((m_folder + "\\" + OwnFile::kChanges).c_str()); // it did not come to read it
    m_book.ended(int(code), m_client.file("status.ini"));
    m_book.read(m_client.file(OwnFile::kShown));
    showAll();
}

void SettingsDialog::showAll()
{
    m_filling = true;
    showViews();
    showLines();
    showField();
    showButtons();
    showSaid();
    m_filling = false;
}

void SettingsDialog::showViews()
{
    show(IDC_VIEW, m_book.first());
    show(IDC_WHERE, !m_book.first());
    text(IDC_WHERE, m_book.title());

    if (auto all = m_book.views(); all != m_views)
    {
        m_views = std::move(all);
        send(IDC_VIEW, CB_RESETCONTENT);

        for (const std::string& v : m_views)
        {
            send(IDC_VIEW, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(v.c_str()));
        }
    }

    send(IDC_VIEW, CB_SETCURSEL, WPARAM(m_book.view()));
}

// Only the cells that are others, so that nothing flickers while somebody types.
void SettingsDialog::showLines()
{
    const bool before = m_filling;
    m_filling = true;
    std::vector<Book::Line> all = m_book.lines();
    const int columns = m_book.first() ? 3 : 2;
    const bool others = columns != m_columns || all.size() != m_lines.size();

    if (others)
    {
        ListLook::columns(item(IDC_SETTINGS), kWidths[!m_book.first()]);
    }

    m_columns = columns;

    while (send(IDC_SETTINGS, LVM_GETITEMCOUNT) > LRESULT(all.size()))
    {
        send(IDC_SETTINGS, LVM_DELETEITEM, all.size());
    }

    for (std::size_t i = 0; i < all.size(); ++i)
    {
        showLine(i, all[i]);
    }

    m_lines = std::move(all);

    if (others)
    {
        ListLook::stretch(item(IDC_SETTINGS), columns);
    }

    LVITEMA chosen = {};
    chosen.state = chosen.stateMask = LVIS_SELECTED | LVIS_FOCUSED;

    const int row = m_book.chosen();
    if (row >= 0 && send(IDC_SETTINGS, LVM_GETNEXTITEM, WPARAM(-1), LVNI_SELECTED) != row)
    {
        send(IDC_SETTINGS, LVM_SETITEMSTATE, WPARAM(row), reinterpret_cast<LPARAM>(&chosen));
        send(IDC_SETTINGS, LVM_ENSUREVISIBLE, WPARAM(row), FALSE);
    }

    m_filling = before;
}

void SettingsDialog::showLine(std::size_t number, const Book::Line& line)
{
    const bool there = number < std::size_t(send(IDC_SETTINGS, LVM_GETITEMCOUNT));
    int column = 0;
    for (const auto part : { &Book::Line::name, &Book::Line::value, &Book::Line::from })
    {
        LVITEMA cell = {};
        cell.mask = LVIF_TEXT;
        cell.iItem = int(number);
        cell.iSubItem = column++;
        cell.pszText = const_cast<char*>((line.*part).c_str());

        if (!there && cell.iSubItem == 0)
        {
            send(IDC_SETTINGS, LVM_INSERTITEMA, 0, reinterpret_cast<LPARAM>(&cell));
        }
        else if (!there || number >= m_lines.size() || m_lines[number].*part != line.*part)
        {
            send(IDC_SETTINGS, LVM_SETITEMA, 0, reinterpret_cast<LPARAM>(&cell));
        }
    }
}

void SettingsDialog::showField()
{
    const Book::Field field = m_book.field();
    const HWND focus = GetFocus();

    const struct
    {
        int id;
        bool there;
    } fields[] =
    {
        { IDC_CHECK, field.control == Control::Check },
        { IDC_CHOICE, field.control == Control::Choice },
        { IDC_TYPED, field.control == Control::Text && !field.secret },
        { IDC_SECRET, field.control == Control::Text && field.secret }
    };

    for (const auto& [id, there] : fields)
    {
        if (focus == item(id) && (!there || !field.can))
        {
            SetFocus(item(IDC_SETTINGS));
        }

        show(id, there);
        EnableWindow(item(id), field.can);
    }

    text(IDC_LABEL, field.label);
    show(IDC_LABEL, !field.label.empty()); // an empty one would still paint over what is in its place
    send(IDC_CHECK, BM_SETCHECK, field.on ? BST_CHECKED : BST_UNCHECKED);

    if (field.choices != m_choices)
    {
        m_choices = field.choices;
        send(IDC_CHOICE, CB_RESETCONTENT);

        for (const std::string& c : m_choices)
        {
            send(IDC_CHOICE, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(c.c_str()));
        }
    }

    send(IDC_CHOICE, CB_SETCURSEL, WPARAM(field.choice));
    text(IDC_TYPED, field.secret ? "" : field.text);
    text(IDC_SECRET, field.secret ? field.text : "");
}

void SettingsDialog::button(int id, const Book::Button* b) const
{
    if (GetFocus() == item(id) && (!b || !b->can))
    {
        SendMessageA(m_window, WM_NEXTDLGCTL, WPARAM(item(IDC_SETTINGS)),
                     TRUE); // a resting button would swallow every key
    }

    if (b)
    {
        text(id, b->title);
    }

    EnableWindow(item(id), b && b->can);
    show(id, b != nullptr);
}

// left, top, width and height, in the units of the dialog's template; false: that is where it was
bool SettingsDialog::put(int id, RECT at) const
{
    MapDialogRect(m_window, &at);
    RECT now;
    GetWindowRect(item(id), &now);
    MapWindowPoints(nullptr, m_window, reinterpret_cast<POINT*>(&now), 2);

    if (now.left == at.left && now.top == at.top && now.right - now.left == at.right &&
        now.bottom - now.top == at.bottom)
    {
        return false;
    }

    MoveWindow(item(id), at.left, at.top, at.right, at.bottom, FALSE);
    RedrawWindow(m_window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN); // all of it: they pass over each other
    return true;
}

void SettingsDialog::showButtons()
{
    const auto all = m_book.buttons();
    const auto foot = m_book.foot();
    // beside the field and below that; without a field in a row in its place
    const bool field = m_book.field().control != Control::Nothing;
    const long more = !m_book.first() && int(all.size()) == Book::kMostButtons && m_book.about().empty()
                          ? kSaidHigh
                          : 0; // a list of entries: nothing is said below it

    if (put(IDC_SETTINGS, { kEdge, kListTop, kWhole, kListHigh + more }))
    {
        ListLook::stretch(item(IDC_SETTINGS), m_columns); // a scroll bar may have come
    }

    for (int i = 0; i < int(all.size()); ++i)
    {
        put(IDC_DO + i, field ? RECT{ kActLeft, i == 0 ? kFieldTop : kSaidTop, kActWide, kActHigh }
                              : RECT{ kEdge + i * (kActWide + 4), kFieldTop + more, kActWide, kActHigh });
    }

    put(IDC_SAID,
        { kEdge, field || !all.empty() ? kSaidTop + 1 : kFieldTop, field ? kActLeft - 2 * kEdge : kWhole, kSaidHigh });

    for (int i = 0; i < Book::kMostButtons; ++i)
    {
        button(IDC_DO + i, i < int(all.size()) ? &all[std::size_t(i)] : nullptr);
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
        !m_client.running()
    };

    button(IDC_JOIN, of(Do::Join));
    button(IDC_DISCARD, of(Do::Discard));
    button(IDOK, m_book.first() ? of(Do::Save) : of(Do::Done));
    button(IDCANCEL, m_book.first() ? &close : of(Do::Cancel));
}

void SettingsDialog::showSaid()
{
    const std::string said = m_client.running() ? "Saving..." : m_book.about();
    text(IDC_SAID, said);
    show(IDC_SAID, !said.empty());
}

std::string SettingsDialog::typed(int id) const
{
    char text[kMostTyped + 8];
    return std::string(text, GetDlgItemTextA(m_window, id, text, sizeof text));
}

void SettingsDialog::text(int id, const std::string& text) const
{
    if (typed(id) != text)
    {
        SetDlgItemTextA(m_window, id, text.c_str());
    }
}

} // namespace updraft::win9x
