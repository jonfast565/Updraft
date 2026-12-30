#include "SettingsWindow.h"

#include "Desktop.h"
#include "Question.h"
#include "RiscFile.h"
#include "updraft/base/Crypto.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/OwnFile.h"

#include <algorithm>

namespace updraft::riscos
{

using legacy::Files;
using legacy::OwnFile;
using legacy::SettingsBook;
using Control = SettingsBook::Control;

namespace
{

constexpr int kWide = 1320;
constexpr int kHigh = 980;
constexpr int kEdge = 20;
constexpr int kInside = kWide - 2 * kEdge;
constexpr int kField = 52;
constexpr int kButton = 60;
constexpr int kFootWide = 204;
constexpr int kFootTop = kHigh - kEdge - kButton;
constexpr int kListTop = 88;
constexpr int kListHigh = ListPane::height(11);
constexpr int kGroupTop = kListTop + kListHigh + 40; // the chosen setting, as in the main window
constexpr int kGroupHigh = kFootTop - kEdge - kGroupTop;
constexpr int kIn = kEdge + 20;
constexpr int kActWide = 280;
constexpr int kActLeft = kWide - kIn - kActWide;
constexpr int kFieldTop = kGroupTop + 28;
constexpr int kFieldWide = kActLeft - kIn - 40;
constexpr int kSaidEnd = kGroupTop + kGroupHigh - 8;
constexpr Box kViewAt =
{
    kEdge,
    kEdge,
    520,
    kField
};
constexpr Box kListAt =
{
    kEdge,
    kListTop,
    kInside,
    kListHigh
};

} // namespace

SettingsWindow::SettingsWindow(legacy::Cli& cli, legacy::Host& host, const std::string& folder)
    : Window({ "Settings", kWide, kHigh }),
      m_cli(cli),
      m_host(host),
      m_folder(folder),
      m_book(host.charset()),
      m_list(*this, kInside),
      m_said(*this, kFieldWide, false, 1),
      m_view(add(Look::Well, kViewAt)),
      m_viewMenu(add(Look::PopUp, { kViewAt.x + kViewAt.wide + 8, kEdge + 4, 44, 44 })),
      m_group(add(Look::Group, { kEdge, kGroupTop, kInside, kGroupHigh })),
      m_label(add(Look::Title, { kIn, kGroupTop - 20, 400, 40 })),
      m_check(add(Look::Check, { kIn, kFieldTop, kFieldWide, kField })),
      m_choice(add(Look::Well, { kIn, kFieldTop, kFieldWide - 60, kField })),
      m_choiceMenu(add(Look::PopUp, { kIn + kFieldWide - 52, kFieldTop + 4, 44, 44 })),
      m_typed(add(Look::Field, { kIn, kFieldTop, kFieldWide, kField })),
      m_secret(add(Look::Secret, { kIn, kFieldTop, kFieldWide, kField }))
{
    for (int i = 0; i < Book::kMostButtons; ++i)
    {
        m_do.push_back(add(Look::Button, { kActLeft, kFieldTop + i * (kButton + 8), kActWide, kButton }));
    }

    for (int i = 0; i < Book::kMostButtons + 1; ++i)
    {
        const bool last = i == Book::kMostButtons; // joining is no answer to the changes, so it stands apart
        const int x = last ? kEdge : kWide - kEdge - kFootWide - i * (kFootWide + 16);

        m_foot.push_back(add(Look::Button, { x, kFootTop, kFootWide, kButton }));
    }

    m_list.onChoose = [this](int row)
    {
        m_book.choose(row);
        show();
    };

    m_list.onOpen = [this](int)
    {
        open();
    };

    m_book.read(OwnFile::view(host, folder).dump());
    Window::open();
    m_list.visible(true);
    m_list.place(kListAt);
    takeKeys();
    show();
}

void SettingsWindow::run(legacy::Cli& cli, legacy::Host& host, const std::string& folder)
{
    SettingsWindow window(cli, host, folder);
    Window* before = Desktop::only(&window);

    while (!window.m_done && !Desktop::ends())
    {
        Desktop::poll(50);
    }

    Desktop::only(before);
}

void SettingsWindow::show()
{
    const bool first = m_book.first();
    const auto views = m_book.views();
    const int view = m_book.view();

    text(m_view, !first ? m_book.title() : std::size_t(view) < views.size() ? views[std::size_t(view)] : "");
    Window::show(m_viewMenu, first);
    showLines();
    showField();
    showButtons();
    m_said.show(m_book.about());
}

std::vector<SettingsWindow::Book::Button> SettingsWindow::foot() const
{
    auto out = m_book.foot(); // from the right

    if (m_book.first())
    {
        out.insert(out.begin() + 1, { Do::Cancel, "Close", true });
    }

    return out;
}

void SettingsWindow::showLines()
{
    static const std::vector<ListPane::Column> kFirst =
    {
        {
            "Setting",
            46
        },
        {
            "Value",
            34
        },
        {
            "From",
            20
        }
    };

    static const std::vector<ListPane::Column> kOther =
    {
        {
            "Name",
            42
        },
        {
            "Value",
            58
        }
    };

    std::vector<ListPane::Row> rows;

    for (const Book::Line& line : m_book.lines())
    {
        rows.push_back(m_book.first() ? ListPane::Row{ line.name, line.value, line.from }
                                      : ListPane::Row{ line.name, line.value });
    }

    m_list.fill(m_book.first() ? kFirst : kOther, std::move(rows), m_book.chosen());
}

void SettingsWindow::showField()
{
    const Book::Field field = m_book.field();
    const bool typing = field.control == Control::Text;
    const bool check = field.control == Control::Check;
    const bool choice = field.control == Control::Choice;

    const auto lines = m_book.lines();
    const int chosen = m_book.chosen();
    const std::string name = chosen >= 0 && std::size_t(chosen) < lines.size() ? lines[std::size_t(chosen)].name : "";

    text(m_label, name);
    move(m_label, { kIn, kGroupTop - 20, std::min(Desktop::width(name) + 24, kFieldWide), 40 });
    Window::show(m_label, !name.empty());
    text(m_check, field.label);
    select(m_check, field.on);
    text(m_choice, field.choice >= 0 && std::size_t(field.choice) < field.choices.size()
                       ? field.choices[std::size_t(field.choice)]
                       : "");
    text(m_typed, field.secret ? "" : field.text);
    text(m_secret, field.secret ? field.text : "");

    const struct
    {
        int icon;
        bool there;
    } all[] =
    {
        { m_check, check },
        { m_choice, choice },
        { m_choiceMenu, choice },
        { m_typed, typing && !field.secret },
        { m_secret, typing && field.secret }
    };

    for (const auto& [icon, there] : all)
    {
        Window::show(icon, there);
        enable(icon, field.can);
    }

    const int top = typing || check || choice ? kFieldTop + kField + 8 : kFieldTop;

    m_said.place({ kIn, top, kFieldWide, kSaidEnd - top });
}

void SettingsWindow::showButtons()
{
    const auto acts = m_book.buttons();
    const auto below = foot();

    for (std::size_t i = 0; i < m_do.size(); ++i)
    {
        Window::show(m_do[i], i < acts.size());

        if (i < acts.size())
        {
            text(m_do[i], acts[i].title);
            enable(m_do[i], acts[i].can);
        }
    }

    for (std::size_t i = 0; i < m_foot.size(); ++i)
    {
        Window::show(m_foot[i], i < below.size());

        if (i < below.size())
        {
            text(m_foot[i], below[i].title);
            enable(m_foot[i], below[i].can);
        }
    }
}

void SettingsWindow::choices(int icon, const std::vector<std::string>& names, int chosen, void (Book::*pick)(int))
{
    std::vector<Menu::Item> items;

    for (std::size_t i = 0; i < names.size(); ++i)
    {
        const auto act = [this, i, pick]
        {
            (m_book.*pick)(int(i));
            show();
        };

        items.push_back({ names[i], act, true, int(i) == chosen });
    }

    int x = 0;
    int y = 0;

    corner(icon, &x, &y);

    if (!items.empty())
    {
        Desktop::menu(std::make_shared<Menu>("Choose", std::move(items)), x, y);
    }
}

void SettingsWindow::clicked(int icon, int button, int, int)
{
    if (icon == m_viewMenu)
    {
        return choices(icon, m_book.views(), m_book.view(), &Book::setView);
    }

    if (icon == m_choiceMenu && m_book.field().can)
    {
        return choices(icon, m_book.field().choices, m_book.field().choice, &Book::pick);
    }

    if (button == kMenu || icon < 0)
    {
        return;
    }

    if (icon == m_check)
    {
        m_book.check(!m_book.field().on);
        return show();
    }

    const auto acts = m_book.buttons();
    const auto below = foot();

    for (std::size_t i = 0; i < acts.size() && i < m_do.size(); ++i)
    {
        if (icon == m_do[i])
        {
            return press(acts[i].what);
        }
    }

    for (std::size_t i = 0; i < below.size() && i < m_foot.size(); ++i)
    {
        if (icon == m_foot[i])
        {
            return press(below[i].what);
        }
    }
}

void SettingsWindow::typed(int icon)
{
    m_book.type(text(icon));
    showLines();
    showButtons();
    m_said.show(m_book.about());
}

bool SettingsWindow::key(int code)
{
    constexpr int kEscape = 27;
    constexpr int kReturn = 13;

    if (code == kEscape)
    {
        return leave(), true;
    }

    if (code != kReturn)
    {
        return m_list.move(code);
    }

    if (!m_book.first())
    {
        const auto acts = m_book.buttons();
        const bool adds = !acts.empty() && acts[0].what == Do::Add && acts[0].can;

        return press(adds ? Do::Add : Do::Done), true;
    }

    return open(), true;
}

void SettingsWindow::open()
{
    const Book::Field field = m_book.field();

    if (field.control == Control::Nothing)
    {
        return press(Do::Open);
    }

    if (field.control == Control::Check && field.can)
    {
        m_book.check(!field.on);
        return show();
    }

    if (field.control == Control::Text && field.can)
    {
        takeKeys(field.secret ? m_secret : m_typed);
    }
}

void SettingsWindow::press(Do what)
{
    if (what == Do::Save)
    {
        return save("settings", m_book.changes());
    }

    if (what == Do::Join)
    {
        return Desktop::say("Drag the file with your fleet's settings from its directory to this window.");
    }

    if (what == Do::Choose)
    {
        return Desktop::say("Drag the folder, or something in it, from the Filer to this window.");
    }

    if (what == Do::Cancel)
    {
        return leave();
    }

    m_book.press(what);
    show();
}

void SettingsWindow::leave()
{
    if (!m_book.first())
    {
        const auto foot = m_book.foot();

        m_book.press(foot.back().what); // Cancel, or Done where there is only that
        return show();
    }

    const int n = m_book.waiting();

    m_done =
        n == 0 || Question::confirm("Settings",
                                    n == 1 ? "One change is not saved." : std::to_string(n) + " changes are not saved.",
                                    "Discard", m_host);
}

void SettingsWindow::dropped(const std::string& path)
{
    const auto acts = m_book.buttons();
    for (const Book::Button& b : acts)
    {
        if (b.what != Do::Choose || !b.can)
        {
            continue;
        }

        const bool folder = RiscFile::kind(path) == RiscFile::Kind::Folder;
        const std::string name = path.substr(path.rfind('.') + 1);
        const bool application = folder && name.starts_with("!");

        m_book.type(folder && !application ? path : path.substr(0, path.rfind('.')));
        return show();
    }

    std::string why;
    const auto file = m_book.first() ? Files::read(m_host, path, legacy::Config::kMaxBytes, &why) : std::nullopt;

    if (!file)
    {
        return;
    }

    const auto joining = m_book.joining(*file);

    if (!joining.problem.empty())
    {
        return Desktop::say(joining.problem);
    }

    std::string question = joining.question;

    if (const auto end = question.find("? "); end != std::string::npos)
    {
        question.replace(end, 2, "?\n\n"); // the fingerprint is compared: it begins a line
    }

    if (Question::confirm("Join a Fleet", question, "Join", m_host))
    {
        save("join", *file);
    }
}

void SettingsWindow::save(const char* verb, const std::string& text)
{
    std::string why;
    const std::string file = m_host.paths().join(m_folder, OwnFile::kChanges);

    m_book.busy(true);
    show();
    Desktop::busy(true);

    if (Files::writePrivate(m_host, file, text, &why))
    {
        const int code = m_cli.run({ verb, file, base::Crypto::sha256Hex(text) });

        m_book.ended(code, m_cli.view().ini());
    }
    else
    {
        m_book.failed(why);
    }

    m_host.remove(file);
    m_book.read(OwnFile::view(m_host, m_folder).dump());
    Desktop::busy(false);
    show();
}

} // namespace updraft::riscos
