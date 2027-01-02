#include "MainWindow.h"

#include "Desktop.h"
#include "Question.h"
#include "RiscSystem.h"
#include "SettingsWindow.h"
#include "Startup.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/FileLine.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/HelpText.h"
#include "updraft/model/SoftwareIcon.h"

#include <algorithm>

namespace updraft::riscos
{

using legacy::Contents;
using legacy::Shelf;
using legacy::View;

namespace
{

constexpr int kWide = 1400;
constexpr int kHigh = 1000;
constexpr int kEdge = 20;
constexpr int kInside = kWide - 2 * kEdge;
constexpr int kButton = 60;
constexpr int kField = 52;
constexpr int kTabsTop = 16;
constexpr int kFindTop = 92;
constexpr int kListTop = 156;
constexpr int kBottom = 868; // of the list and what is said below it
constexpr int kFoot = 888;
constexpr int kFilterWide = 240;
constexpr int kActWide = 260;
constexpr int kActLeft = kWide - kEdge - 20 - kActWide;
constexpr int kTextLeft = kEdge + 110;
constexpr int kTextWide = kActLeft - kTextLeft - 20;
constexpr int kNotesHigh = 180;
constexpr Box kWells[2] =
{
    {
        kEdge,
        kFoot + 46,
        380,
        36
    },
    {
        kEdge + 400,
        kFoot + 46,
        380,
        36
    }
};
constexpr std::uint32_t kLookAgain = 300; // hundredths of a second
constexpr std::uint32_t kFilesAgain = 100;
constexpr const char* kViewFile = "view.txt";

} // namespace

MainWindow::MainWindow(legacy::Cli& cli, RiscHost& host)
    : Window({ "Updraft", kWide, kHigh }),
      m_cli(cli),
      m_host(host),
      m_folder(RiscHost::programFolder()),
      m_contents(host.listsPrograms()),
      m_pictures(host, m_folder),
      m_list(*this, kInside),
      m_icons(*this, kInside),
      m_text(*this, kTextWide, false, 1),
      m_notes(*this, kInside - 40, true, 0),
      m_watch(host, cli)
{
    addIcons();

    m_list.onChoose = [this](int row)
    {
        selected(row);
    };

    m_icons.onChoose = m_list.onChoose;

    m_icons.onPicture = [this](int index, const Box& at)
    {
        Pictures::Sprite& s = m_pictures.of(m_contents.shelf().at(index), SoftwareIcon::kLarge);

        picture(at, s.of(), s.first());
    };

    std::string why;
    const std::string file = m_host.paths().join(m_folder, kViewFile);
    const auto view = legacy::Files::exists(m_host, file) ? legacy::Files::read(m_host, file, 16, &why) : std::nullopt;

    m_contents.shelf().icons(!view || base::Text::trimmed(*view) != "list");
    m_contents.show(m_cli.view());
}

void MainWindow::addIcons()
{
    const int count = Contents::kTabs;
    const int wide = (kInside - (count - 1) * 8) / count;
    for (int i = 0; i < count; ++i)
    {
        m_tabs.push_back(add(Look::Tab, { kEdge + i * (wide + 8), kTabsTop, wide, kButton }, Contents::name(Tab(i))));
    }

    for (int i = 0; i < Shelf::kFilters; ++i)
    {
        const int x = kEdge + i * (kFilterWide + 56);

        m_filters.push_back(add(Look::Well, { x, kFindTop, kFilterWide, kField }));
        m_filters.push_back(add(Look::PopUp, { x + kFilterWide + 6, kFindTop + 4, 44, 44 }));
    }

    m_view = add(Look::Button, { kEdge + 3 * (kFilterWide + 56), kFindTop, 150, kField }, "As List");
    m_findLabel = add(Look::Right, { kWide - kEdge - 310, kFindTop, 86, kField }, "Find:");
    m_find = add(Look::Field, { kWide - kEdge - 220, kFindTop, 220, kField });
    m_group = add(Look::Group, { kEdge, 600, kInside, 200 });
    m_title = add(Look::Title, { kEdge + 20, 580, 400, 40 });
    m_tones[0] = add(Look::Note, { kEdge + 16, 620, 80, 80 });
    m_tones[1] = add(Look::Warning, { kEdge + 16, 620, 80, 80 });
    m_tones[2] = add(Look::Error, { kEdge + 16, 620, 80, 80 });
    m_first = add(Look::Button, { kActLeft, 620, kActWide, kButton });
    m_second = add(Look::Button, { kActLeft, 690, kActWide, kButton }, "Remove...");
    m_status = add(Look::Label, { kEdge, kFoot, 800, 40 });
    m_place = add(Look::Label, { kEdge, kFoot + 44, 800, 40 });

    for (int i = 0; i < 2; ++i)
    {
        m_wells[i] = add(Look::Well, kWells[i]);
        m_bars[i] = add(Look::Bar, kWells[i]);
    }

    m_check = add(Look::Button, { kWide - kEdge - 520, kFoot + 14, 250, kButton }, "Check Now");
    m_update = add(Look::Default, { kWide - kEdge - 254, kFoot + 10, 254, kButton + 8 }, "Update Now");
}

bool MainWindow::hasText() const
{
    if (m_tab == Tab::History)
    {
        return !m_contents.rows(m_tab).empty();
    }

    const Contents::Detail said = detail();

    return m_tab != Tab::Computer || !said.text.empty() || !m_contents.mainButton(m_tab).title.empty();
}

// The list has the whole page, except above what is said about the chosen line, which is as high as it needs.
void MainWindow::arrange()
{
    if (!isOpen())
    {
        return; // it is done when somebody opens it
    }

    const bool box = hasText();
    const Contents::Button act = m_contents.mainButton(m_tab);
    const bool two = m_tab == Tab::Software;
    const int text = std::clamp(m_text.needs(), 72, 6 * TextPane::kLine);
    const int inside = std::max({ text, act.title.empty() ? 0 : kButton, two ? 2 * kButton + 8 : 0 });
    const int least = 32 + inside + 16 + (hasNotes() ? kNotesHigh + 12 : 0);
    const int gap = box ? 28 : 0;
    const int room = box ? kBottom - least : kBottom;
    const int listTop = Contents::canSeek(m_tab) ? kListTop : kFindTop;
    const int listHigh = asIcons() ? room - gap - listTop : ListPane::height(ListPane::rowsIn(room - gap - listTop));
    const int top = listTop + listHigh + gap;
    const int high = kBottom - top;

    show(m_group, box);
    show(m_title, box);
    show(m_second, box && two);

    if (box)
    {
        move(m_group, { kEdge, top, kInside, high });
        move(m_title, { kEdge + 20, top - 20, std::min(Desktop::width(Window::text(m_title)) + 24, 900), 40 });
        m_text.place({ kTextLeft, top + 28, kTextWide, inside });

        for (const int tone : m_tones)
        {
            move(tone, { kEdge + 16, top + 26, 80, 80 });
        }

        move(m_first, { kActLeft, top + 28, kActWide, kButton });
        move(m_second, { kActLeft, top + 28 + kButton + 8, kActWide, kButton });
    }
    else
    {
        m_text.close();
    }

    if (hasNotes())
    {
        m_notes.place({ kEdge + 20, kBottom - 16 - kNotesHigh, kInside - 40, kNotesHigh });
    }
    else
    {
        m_notes.close();
    }

    arrangeList({ kEdge, listTop, kInside, listHigh });
}

void MainWindow::arrangeList(const Box& at)
{
    const bool seeks = Contents::canSeek(m_tab);
    const bool shelf = m_tab == Tab::Software;

    show(m_findLabel, seeks);
    show(m_find, seeks);
    show(m_view, shelf);

    for (std::size_t i = 0; i < m_filters.size(); ++i)
    {
        show(m_filters[i], shelf || (m_tab == Tab::History && i < 2));
    }

    m_list.visible(!asIcons());

    if (asIcons())
    {
        m_icons.place(at);
    }
    else
    {
        m_icons.close();
        m_list.place(at);
    }
}

void MainWindow::openTab(int tab)
{
    m_fact = -1;
    m_tab = Tab(tab);

    for (std::size_t i = 0; i < m_tabs.size(); ++i)
    {
        select(m_tabs[i], int(i) == tab);
    }

    if (isLive())
    {
        look();
    }

    text(m_find, m_contents.sought(m_tab));
    takeKeys();
    showAll();
}

void MainWindow::show()
{
    const bool fresh = !isOpen();

    open();

    if (fresh)
    {
        openTab(int(m_tab));
    }

    takeKeys();
}

void MainWindow::showAll()
{
    showList();
    showDetail();
    showState();
}

void MainWindow::showList()
{
    const auto rows = m_contents.rows(m_tab);
    std::vector<ListPane::Column> columns;

    for (const Contents::Column& c : Contents::columns(m_tab))
    {
        columns.push_back({ c.title, c.percent });
    }

    if (m_tab == Tab::Software)
    {
        showShelf();
    }

    if (m_tab == Tab::History)
    {
        const std::string chosen = m_contents.narrowed(m_tab);

        text(m_filters[0], chosen.empty() ? "Everything" : chosen);
    }

    m_list.onPicture = nullptr;

    if (m_tab == Tab::Software)
    {
        m_list.onPicture = [this](int row, const Box& at)
        {
            Pictures::Sprite& s = m_pictures.of(m_contents.shelf().at(row), SoftwareIcon::kSmall);

            picture(at, s.of(), s.first());
        };
    }

    const int chosen = m_tab == Tab::Updates    ? m_contents.row()
                       : m_tab == Tab::Software ? m_contents.shelf().row()
                       : m_tab == Tab::Programs ? m_contents.running().row()
                       : m_tab == Tab::Files    ? m_contents.files().row()
                       : m_tab == Tab::History  ? std::clamp(m_event, 0, std::max(0, int(rows.size()) - 1))
                       : m_tab == Tab::Computer ? m_fact
                                                : -1;

    m_list.fill(columns, rows, m_tab == Tab::Updates && m_contents.selected().empty() ? -1 : chosen);
}

void MainWindow::showShelf()
{
    const Shelf& shelf = m_contents.shelf();
    std::vector<IconPane::Item> items;

    for (int i = 0; i < shelf.count(); ++i)
    {
        items.push_back({ shelf.at(i).name, shelf.at(i).said() });
    }

    for (int i = 0; i < Shelf::kFilters; ++i)
    {
        const auto by = Shelf::By(i);

        text(m_filters[std::size_t(i) * 2],
             Desktop::cut(shelf.choices(by)[std::size_t(shelf.filter(by))], kFilterWide - 24));
    }

    text(m_view, shelf.icons() ? "As List" : "As Icons");
    m_icons.fill(std::move(items), shelf.row());
}

// What the chosen line has no room for. A key of this computer has to be read out, so it must be there whole.
Contents::Detail MainWindow::detail() const
{
    if (m_tab == Tab::History)
    {
        return m_contents.aboutEvent(m_list.chosen());
    }

    const auto facts = m_tab == Tab::Computer ? m_contents.rows(m_tab) : std::vector<std::vector<std::string>>();
    const bool one = m_fact >= 0 && std::size_t(m_fact) < facts.size() && facts[std::size_t(m_fact)].size() > 1;

    return one ? Contents::Detail
    {
        View::Tone::Neutral,
        facts[std::size_t(m_fact)][0],
        facts[std::size_t(m_fact)][1],
        {}
    }
               : m_contents.detail(m_tab);
}

void MainWindow::showDetail()
{
    const Contents::Detail said = detail();
    const int tone = said.tone == View::Tone::Danger ? 2 : said.tone == View::Tone::Warning ? 1 : 0;

    text(m_title, said.title.empty() ? "About" : said.title);
    m_text.show(said.text);
    m_notes.show(said.notes);
    arrange();

    for (int i = 0; i < 3; ++i)
    {
        show(m_tones[i], hasText() && !said.text.empty() && i == tone);
    }
}

void MainWindow::showState()
{
    const Contents::Button first = m_contents.mainButton(m_tab);
    const bool updates = m_tab == Tab::Updates;
    const Action action = updates ? Action::Install : first.action;
    const std::string title = updates ? "Install Now" : first.title;

    text(m_first, title.empty() && m_tab == Tab::Software ? "Install" : title);
    show(m_first, hasText() && (!title.empty() || m_tab == Tab::Software));
    enable(m_first, !title.empty() && m_contents.can(action));
    enable(m_second, m_contents.can(Action::Remove));
    enable(m_check, m_contents.can(Action::Check));
    enable(m_update, m_contents.can(Action::UpdateAll));
    showProgress();
}

void MainWindow::showProgress()
{
    const bool busy = m_contents.isBusy();
    const legacy::Bars& bars = m_contents.bars();
    const int percents[2] = { bars.percent(), bars.all() };

    text(m_status, Desktop::cut(m_contents.status(), 780));
    text(m_place, busy ? "" : Desktop::cut(m_contents.place(), 780));
    show(m_place, !busy);

    for (int i = 0; i < 2; ++i)
    {
        const bool there = busy && (i == 0 || bars.several());

        show(m_wells[i], there);

        if (there)
        {
            fill(m_bars[i], kWells[i], percents[i]);
        }
        else
        {
            show(m_bars[i], false);
        }
    }
}

void MainWindow::working(const std::string& what)
{
    const std::string said = m_contents.status();

    m_contents.bars().working(what);

    if (m_contents.status() != said)
    {
        showProgress();
    }

    Desktop::rest();
}

void MainWindow::progress(int percent)
{
    if (m_contents.bars().progress(percent))
    {
        showProgress();
    }

    Desktop::rest();
}

void MainWindow::selected(int row)
{
    if (m_tab == Tab::Updates)
    {
        m_contents.select(row);
    }
    else if (m_tab == Tab::Software)
    {
        m_contents.choose(row);
    }
    else if (m_tab == Tab::Programs)
    {
        m_contents.running().choose(row);
    }
    else if (m_tab == Tab::Files)
    {
        m_contents.files().choose(row);
    }
    else if (m_tab == Tab::History)
    {
        m_event = row;
    }
    else if (m_tab == Tab::Computer)
    {
        m_fact = row;
    }
    else
    {
        return;
    }

    showDetail();
    showState();
}

void MainWindow::act(Action action)
{
    if (!m_contents.can(action))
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

    const auto question = m_contents.question(action, m_host.now());
    if ((question && !Question::ask(action, *question, m_host, &answer)) || !m_contents.can(action))
    {
        return;
    }

    perform(m_contents.task(action, answer));
}

void MainWindow::perform(const Contents::Task& task)
{
    m_contents.busy(task.saying);
    showState();

    if (!m_quiet)
    {
        Desktop::busy(true);
    }

    m_cli.run(task.arguments);

    if (!m_quiet)
    {
        Desktop::busy(false);
    }

    ended();
}

// Saving settings gets here as well: it checks, and may install.
void MainWindow::ended()
{
    m_contents.busy({});
    m_contents.show(m_cli.view());
    m_pictures.forget();
    m_watch.checked();

    for (const legacy::ProductStatus& p : m_cli.products())
    {
        m_renewed = m_renewed || p.renewed;
    }

    showAll();
}

void MainWindow::check(bool quietly)
{
    if (!m_contents.can(Action::Check))
    {
        return;
    }

    m_quiet = quietly;
    perform(m_contents.task(Action::Check));
    m_quiet = false;
}

void MainWindow::look()
{
    if (m_tab == Tab::Files)
    {
        std::string why;

        m_contents.files().read(
            legacy::Files::read(m_host, m_host.paths().join(m_folder, legacy::FileLine::kList), 64 * 1024, &why)
                .value_or(""));
        m_nextLook = RiscSystem::ticks() + kFilesAgain;
        return;
    }

    m_contents.look(m_tasks);
    m_nextLook = RiscSystem::ticks() + kLookAgain;
}

// Also while the client works: this is about what it does.
void MainWindow::lookAgain()
{
    if (isOpen() && isLive() && std::int32_t(RiscSystem::ticks() - m_nextLook) >= 0)
    {
        look();
        showAll();
    }
}

void MainWindow::stopFiles()
{
    std::string why;

    legacy::FileLine::ask(m_host, m_folder, m_contents.files().stop(), &why);
    showAll();
}

void MainWindow::idle()
{
    if (!m_contents.isBusy() && !m_asking && !m_renewed && wantsCheck())
    {
        return check(true);
    }

    lookAgain();
}

// Whoever clicks or types here doesn't wait for a server: the desktop keeps that until the question is over.
bool MainWindow::wantsCheck()
{
    const auto goesOn = []
    {
        return !Desktop::isKeeping();
    };

    m_asking = true;
    Desktop::hold(true);

    const bool wants = m_watch.wants(goesOn);

    m_asking = false;
    Desktop::hold(false);
    return wants;
}

void MainWindow::endProgram()
{
    constexpr std::uint32_t kSoon = 60; // it needs a moment

    const auto question = m_contents.question(Action::End, m_host.now());
    std::string answer;
    if (!question || !Question::ask(Action::End, *question, m_host, &answer))
    {
        return;
    }

    m_contents.endProgram(m_tasks);
    m_nextLook = RiscSystem::ticks() + kSoon;
    showDetail();
    showState();
}

void MainWindow::settings()
{
    if (m_contents.isBusy())
    {
        return;
    }

    SettingsWindow::run(m_cli, m_host, m_folder);
    ended();
}

void MainWindow::help()
{
    m_help.open(legacy::HelpText::of(m_tab));
}

void MainWindow::shelfAsIcons(bool icons)
{
    std::string why;

    m_contents.shelf().icons(icons);
    legacy::Files::write(m_host, m_host.paths().join(m_folder, kViewFile), icons ? "icons" : "list", &why);
    openTab(int(Tab::Software));
}

void MainWindow::copy()
{
    if (m_tab == Tab::Computer && m_fact >= 0)
    {
        return Desktop::copy(detail().text);
    }

    if (const std::string text = m_contents.copied(m_list.chosen()); m_tab == Tab::History && !text.empty())
    {
        Desktop::copy(text);
    }
}

void MainWindow::filterMenu(int which)
{
    Items items;
    int x = 0;
    int y = 0;

    corner(m_filters[std::size_t(which) * 2 + 1], &x, &y);

    if (m_tab == Tab::History)
    {
        return Desktop::menu(historyMenu(), x, y);
    }

    const auto by = Shelf::By(which);

    const auto& names = m_contents.shelf().choices(by);
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        const auto choose = [this, by, i]
        {
            m_contents.shelf().filter(by, int(i));
            showAll();
        };

        items.push_back({ names[i], choose, true, int(i) == m_contents.shelf().filter(by) });
    }

    Desktop::menu(std::make_shared<Menu>(Shelf::name(by), std::move(items)), x, y);
}

void MainWindow::press(int icon)
{
    if (icon == m_check)
    {
        return act(Action::Check);
    }

    if (icon == m_update)
    {
        return act(Action::UpdateAll);
    }

    if (icon == m_second)
    {
        return act(Action::Remove);
    }

    if (icon == m_view)
    {
        return shelfAsIcons(!m_contents.shelf().icons());
    }

    if (icon != m_first)
    {
        return;
    }

    if (m_tab == Tab::Computer)
    {
        return Desktop::menuAtPointer(subjectMenu());
    }

    act(m_tab == Tab::Updates ? Action::Install : m_contents.mainButton(m_tab).action);
}

void MainWindow::clicked(int icon, int button, int, int)
{
    if (button == kMenu)
    {
        return Desktop::menuAtPointer(menu());
    }

    if (icon < 0)
    {
        return takeKeys();
    }

    const auto tab = std::ranges::find(m_tabs, icon);
    if (tab != m_tabs.end())
    {
        return openTab(int(tab - m_tabs.begin()));
    }

    const auto filter = std::ranges::find(m_filters, icon);
    if (filter != m_filters.end())
    {
        return filterMenu(int(filter - m_filters.begin()) / 2);
    }

    if (const int column = m_list.heading(icon); column >= 0 && m_tab == Tab::Software)
    {
        m_contents.shelf().sort(column);
        return showList();
    }

    press(icon);
}

void MainWindow::typed(int icon)
{
    m_contents.seek(m_tab, text(icon));
    showAll();
}

bool MainWindow::key(int code)
{
    constexpr int kReturn = 13;
    constexpr int kEscape = 27;
    constexpr int kTab = 0x18a;
    constexpr int kBack = 0x19a; // with Shift
    constexpr int kF1 = 0x181;
    constexpr int kF4 = 0x184;
    constexpr int kF5 = 0x185;
    constexpr int kCopy = 3; // Ctrl C
    const int tabs = Contents::kTabs;
    switch (code)
    {
    case kF1:
        return help(), true;
    case kF4:
        return takeKeys(Contents::canSeek(m_tab) ? m_find : -1), true;
    case kF5:
        return act(Action::Check), true;
    case kCopy:
        return copy(), true;
    case kTab:
        return openTab((int(m_tab) + 1) % tabs), true;
    case kBack:
        return openTab((int(m_tab) + tabs - 1) % tabs), true;
    case kEscape:
        if (!m_contents.sought(m_tab).empty())
        {
            m_contents.seek(m_tab, "");
            text(m_find, "");
            showAll();
        }

        return takeKeys(), true;
    case kReturn: // it must not install what nobody looks at, nor everything when only what was found shows
        if (m_tab != Tab::Software && m_contents.sought(m_tab).empty())
        {
            act(Action::UpdateAll);
        }

        return true;
    default:
        return asIcons() ? m_icons.move(code) : m_list.move(code);
    }
}

Menu::Item MainWindow::item(const char* text, Action action, bool line)
{
    const auto run = [this, action]
    {
        act(action);
    };

    return
    {
        text, run,
        m_contents.can(action) && (action != Action::End || m_tab == Tab::Programs) &&
            (action != Action::Stop || m_tab == Tab::Files),
        false, line
    };
}

std::shared_ptr<Menu> MainWindow::productMenu()
{
    return std::make_shared<Menu>(
        "Product", Items
        {
            item("Install Now", Action::Install), item("Install in the Next Window", Action::NextWindow),
            item("Install Later...", Action::AtTime, true), item("Skip This Version", Action::Skip),
            item("Offer It Again", Action::OfferAgain), item("Channel...", Action::Channel, true),
            item("Install Again", Action::Reinstall), item("Roll Back...", Action::RollBack)
        });
}

std::shared_ptr<Menu> MainWindow::softwareMenu()
{
    const auto as = [this](bool icons)
    {
        return [this, icons]
        {
            shelfAsIcons(icons);
        };
    };

    const auto all = [this]
    {
        m_contents.shelf().showAll();
        openTab(int(Tab::Software));
    };

    const bool icons = m_contents.shelf().icons();

    return std::make_shared<Menu>("Software", Items
    {
        { "Show All", all, true, false, true },
        item("Install", Action::Get),
        item("Ask for It...", Action::Ask),
        item("Remove...", Action::Remove, true),
        { "As Icons", as(true), true, icons },
        { "As a List", as(false), true, !icons }
    });
}

std::shared_ptr<Menu> MainWindow::historyMenu()
{
    Items items;

    const char* names[] = { "Everything", "Installs", "Problems" };
    for (int i = 0; i < 3; ++i)
    {
        const auto choose = [this, i]
        {
            m_contents.filter(Contents::Filter(i));
            openTab(int(Tab::History));
        };

        items.push_back({ names[i], choose, true, int(m_contents.filter()) == i, i == 2 });
    }

    const auto take = [this]
    {
        copy();
    };

    items.push_back({ "Copy  ^C", take, m_tab == Tab::History && !m_contents.copied(m_list.chosen()).empty() });
    return std::make_shared<Menu>("History", std::move(items));
}

std::shared_ptr<Menu> MainWindow::subjectMenu()
{
    Items items;

    const auto names = Contents::subjects();
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        const auto ask = [this, i]
        {
            m_contents.about(int(i));
            act(Action::Help);
        };

        items.push_back({ names[i] + "...", ask, m_contents.can(Action::Help) });
    }

    return std::make_shared<Menu>("Ask for Help", std::move(items));
}

std::shared_ptr<Menu> MainWindow::menu()
{
    const auto open = [this]
    {
        settings();
    };

    const auto read = [this]
    {
        help();
    };

    return std::make_shared<Menu>("Updraft", Items
    {
        item("Check Now  F5", Action::Check),
        item("Update Now", Action::UpdateAll, true),
        { "Product", {}, true, false, false, productMenu() },
        { "Software", {}, true, false, false, softwareMenu() },
        { "History", {}, true, false, false, historyMenu() },
        item("End Program...", Action::End, true),
        item("Stop Files", Action::Stop),
        { "Settings...", open, !m_contents.isBusy() },
        { "Ask for Help", {}, true, false, false, subjectMenu() },
        { "Help...  F1", read }
    });
}

std::shared_ptr<Menu> MainWindow::iconMenu()
{
    const auto about = []
    {
        Desktop::say(std::string("Updraft ") + base::BuildVersion::text() + " for RISC OS 5");
    };

    const auto read = [this]
    {
        help();
    };

    const auto pause = [this]
    {
        act(m_contents.isPaused() ? Action::Resume : Action::Pause);
    };

    const auto starts = [this]
    {
        if (const std::string why = Startup::set(!Startup::is(), m_folder); !why.empty())
        {
            Desktop::say(why);
        }
    };

    const auto open = [this]
    {
        settings();
    };

    return std::make_shared<Menu>("Updraft",
                                  Items
                                  {
                                      { "About Updraft...", about },
                                      { "Help...", read, true, false, true },
                                      item("Check Now", Action::Check),
                                      item("Update Now", Action::UpdateAll),
                                      { "Pause Updates", pause, !m_contents.isBusy(), m_contents.isPaused(), true },
                                      { "Start with the Desktop", starts, true, Startup::is() },
                                      { "Settings...", open, !m_contents.isBusy(), false, true },
                                      { "Quit", &Desktop::end }
                                  });
}

} // namespace updraft::riscos
