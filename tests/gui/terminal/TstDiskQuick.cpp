#include "DiskQuickRig.h"

#include "updraft/base/Fs.h"
#include "updraft/session_ui/DiskWords.h"

#include <QGuiApplication>

using base::Fs;
using fleet_ui::DiskDesk;
using fleet_ui::DiskFolder;
using fleet_ui::DiskWords;
using test::QuickLook;

class TstDiskQuick
{
#ifdef __linux__
    static constexpr const char* kTaken = "report.pdf"; // there REPORT.pdf is another file
#else
    static constexpr const char* kTaken = "REPORT.pdf";
#endif

public:
    void cleanup() { keys::KeyRing::use(nullptr); }

    // Everything there is to do with files, one after the other, in the window.
    void filesGoBothWaysAndAreChanged()
    {
        DiskQuickRig rig;
        QQuickWindow* window = rig.c->w();

        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "files-1-ask");
        rig.start(true);
        rig.look("");

        DiskDesk* desk = rig.desk();
        DiskFolder* folder = desk->folder();

        UPDRAFT_COMPARE(rig.names(), QString("archive, logs, notes.txt, %1, report.pdf").arg(DiskQuickRig::kMarked));
        REQUIRE((!QuickLook::enabled(window, "get") && !QuickLook::enabled(window, "delete")));
        REQUIRE((QuickLook::enabled(window, "sendHere") && QuickLook::enabled(window, "newFolder")));
        folder->sortBy(DiskFolder::Size);
        UPDRAFT_TRY(rig.names() == QString("archive, logs, report.pdf, notes.txt, %1").arg(DiskQuickRig::kMarked),
                    5000);
        REQUIRE(rig.c->click("hidden"));
        UPDRAFT_TRY(rig.names().contains(".profile"), 5000);
        rig.c->write("folderSearch", "zzz");
        UPDRAFT_TRY(folder->state() == DiskFolder::NoMatch, 5000);
        REQUIRE(rig.c->shown("folderEmpty"));
        rig.c->write("folderSearch", "");
        UPDRAFT_TRY(rig.names().contains(".profile"), 5000);
        REQUIRE(rig.c->click("tick-report.pdf"));
        REQUIRE(rig.c->click("tick-logs"));
        UPDRAFT_COMPARE(rig.c->text("folderAbout"), QString("2 ticked, 1 of them folders"));

        // the tree beside it has the folder in sight, and opens and closes
        const auto branch = [&](const std::string& path)
        {
            return desk->tree()->rows()->rowOf(QString::fromStdString(rig.there(path)));
        };

        const QString top = QString::fromStdString(rig.there());

        REQUIRE(desk->tree()->rows()->rowOf(top) > 0);
        REQUIRE(branch("logs") < 0);
        desk->tree()->toggle(top);
        UPDRAFT_TRY(branch("logs") == desk->tree()->rows()->rowOf(top) + 2, 5000);
        desk->tree()->open(QString::fromStdString(rig.there("logs")), true); // it has no folders: the sign goes
        UPDRAFT_TRY(desk->tree()->rows()->rows()[branch("logs")]["sign"].toInt() == fleet_ui::DiskTree::None, 5000);
        desk->tree()->toggle(top);
        REQUIRE(branch("logs") < 0);
        desk->tree()->toggle(top);

        // what is known of a file, what is in it, and the history says who looked
        fleet_ui::DiskInspector* seen = desk->inspector();

        DiskQuickRig::fill(rig.there("plain.txt"), "one <b>line</b>\r\nand \x1b another\n");
        DiskQuickRig::fill(rig.there("long.bin"), std::string(200'000, '\0') + "end");
        desk->refresh();
        UPDRAFT_TRY(rig.names().contains("plain.txt") && rig.names().contains("long.bin"), 5000);
        folder->choose("plain.txt");
        UPDRAFT_TRY(seen->state() == fleet_ui::DiskInspector::Filled, 5000);
        REQUIRE(seen->facts().size() > 5);
        REQUIRE(rig.history().find("looked into") == std::string::npos);
        QuickLook::snapBoth(window, "files-7-details");
        REQUIRE(rig.c->click("inspect1"));
        UPDRAFT_TRY(seen->state() == fleet_ui::DiskInspector::Filled, 5000);
        UPDRAFT_COMPARE(seen->text(), QString::fromUtf8("one <b>line</b>\nand \xef\xbf\xbd another\n"));
        UPDRAFT_TRY(rig.history().find("looked into") != std::string::npos, 5000);
        QuickLook::snapBoth(window, "files-7-text");
        folder->choose("long.bin");
        UPDRAFT_TRY(seen->state() == fleet_ui::DiskInspector::NoText, 5000);
        REQUIRE(rig.c->click("inspect2"));
        UPDRAFT_TRY(seen->state() == fleet_ui::DiskInspector::Filled && !seen->before() && seen->after(), 5000);
        UPDRAFT_COMPARE(seen->where(), QString("Part 1 of 4"));
        REQUIRE(!seen->whyNotAt("200003").isEmpty());
        seen->goTo("0x30d40");
        UPDRAFT_TRY(seen->where() == "Part 4 of 4" && !seen->after(), 5000);
        REQUIRE(seen->lines().last().startsWith("00030d40  65 6e 64"));
        QuickLook::snapBoth(window, "files-7-hex");
        REQUIRE(QuickLook::enabled(window, "download"));
        REQUIRE(rig.c->click("inspect0"));
        Fs::remove(rig.there("plain.txt"));
        Fs::remove(rig.there("long.bin"));
        desk->refresh();
        UPDRAFT_TRY(!rig.names().contains("long.bin") && seen->name().isEmpty(), 5000);

        // a name that is somewhere below
        DiskQuickRig::fill(rig.there("logs/2026/needle.txt"), "here");
        desk->search("NEEDLE");
        UPDRAFT_TRY(!folder->searching(), 10000);
        UPDRAFT_TRY(rig.names() == "logs/2026/needle.txt", 5000);
        REQUIRE(folder->found().startsWith("1 found"));
        REQUIRE(!QuickLook::enabled(window, "newFolder"));
        QuickLook::snapBoth(window, "files-8-found");
        desk->openRow("logs/2026/needle.txt");
        UPDRAFT_TRY(folder->chosen() == "needle.txt" && !folder->results(), 5000);
        REQUIRE(folder->path().endsWith("logs/2026"));
        Fs::removeTree(rig.there("logs/2026"));
        rig.look("");
        REQUIRE(rig.c->click("tick-report.pdf"));
        REQUIRE(rig.c->click("tick-logs"));

        // to this computer
        rig.getTo = QString::fromStdString(rig.here("got"));
        REQUIRE(rig.c->click("get"));
        UPDRAFT_TRY(Fs::readFile(rig.here("got/logs/two.log"), 100).value_or("") == "22", 10000);
        UPDRAFT_TRY(Fs::readFile(rig.here("got/report.pdf"), 1 << 20).value_or("").size() == 300'000, 10000);

        // each has an operation, and a bar, of its own below the machine
        const auto isAt = [&](qsizetype i)
        {
            return desk->queue()->rows()->rows().size() == 3 && desk->queue()->rows()->rows()[i]["here"].toBool();
        };

        UPDRAFT_TRY(isAt(1) && isAt(2), 10000);
        UPDRAFT_COMPARE(desk->queue()->rows()->rows()[0]["depth"].toInt(), 0);
        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "files-2-folder");

        // once more: what is there is not replaced without a word
        REQUIRE(rig.c->click("get"));
        QuickLook::snapBoth(window, "files-3-replace");
        rig.c->answer(false);
        UPDRAFT_COMPARE(desk->queue()->rows()->count(), 3);

        // and from it
        rig.toSend = { QString::fromStdString(rig.here("letter.txt")) };
        desk->sendFiles();
        UPDRAFT_TRY(Fs::readFile(rig.there("letter.txt"), 100).value_or("") == "dear machine", 10000);
        UPDRAFT_TRY(rig.names().contains("letter.txt"), 10000); // the folder was read again

        // copied within the machine
        REQUIRE(rig.c->click("tick-logs")); // no longer
        REQUIRE(rig.c->click("carry"));
        REQUIRE((rig.c->shown("carried") && !QuickLook::enabled(window, "copyHere")));
        rig.look("archive");
        UPDRAFT_COMPARE(int(folder->state()), int(DiskFolder::Empty));
        QuickLook::snapBoth(window, "files-4-carried");
        REQUIRE(rig.c->click("copyHere"));
        UPDRAFT_TRY(rig.names() == "report.pdf", 10000);
        REQUIRE((!rig.c->shown("carried") && Fs::existsAny(rig.there("report.pdf"))));

        // a new folder, another name
        REQUIRE(rig.c->click("newFolder"));
        rig.c->write("newName", kTaken);
        UPDRAFT_TRY(!desk->naming()->problem().isEmpty(), 5000); // the machine knows
        QuickLook::snapBoth(window, "files-5-name");
        rig.c->write("newName", "May");
        rig.c->answer(true);
        UPDRAFT_TRY(rig.names() == "May, report.pdf", 10000);
        folder->choose("May");
        REQUIRE(rig.c->click("rename"));
        rig.c->write("newName", "June");
        rig.c->answer(true);
        UPDRAFT_TRY(rig.names() == "June, report.pdf", 10000);

        // gone for good, after it was said how much it is
        folder->choose("report.pdf");
        REQUIRE(rig.c->click("delete"));
        UPDRAFT_TRY(desk->sure()->title() == "Delete report.pdf on build-04?", 5000);
        REQUIRE(desk->sure()->words().startsWith("1 file or folder, 293.0 KiB"));
        rig.c->answer(false);
        REQUIRE(Fs::existsAny(rig.there("archive/report.pdf")));
        REQUIRE(rig.c->click("delete"));
        UPDRAFT_TRY(!desk->said().isEmpty() || !desk->sure()->title().isEmpty(), 5000);
        test::Wait::wait(400);
        rig.c->answer(true);
        UPDRAFT_TRY(rig.names() == "June", 10000);
        REQUIRE(!Fs::existsAny(rig.there("archive/report.pdf")));

        UPDRAFT_TRY(rig.history().find("delete") != std::string::npos, 5000);
        REQUIRE(rig.c->click("up"));
        UPDRAFT_TRY(rig.names().contains("archive"), 5000);
        REQUIRE(rig.c->click("end"));
        rig.c->answer(true);
        UPDRAFT_TRY(!desk->live() && !desk->inSession(), 5000);
    }

    void whoMayOnlyLookCanGet()
    {
        DiskQuickRig rig(false);

        REQUIRE(rig.c->click("scope1"));
        REQUIRE(rig.c->click("start"));
        UPDRAFT_TRY(rig.c->problem() == DiskWords::reason("files-change-off"), 15000);
        REQUIRE(rig.c->click("scope0"));
        rig.start(false);
        rig.look("");
        rig.desk()->folder()->choose("notes.txt");
        QuickLook::settle();

        QQuickWindow* window = rig.c->w();

        REQUIRE((QuickLook::enabled(window, "get") && !QuickLook::enabled(window, "delete") &&
                 !QuickLook::enabled(window, "sendHere") && !QuickLook::enabled(window, "newFolder")));
        UPDRAFT_COMPARE(rig.c->text("folderWhy"), QString("This session is only to look and get."));
        QuickLook::snapBoth(window, "files-6-only-look");

        // the agent's own folder stays closed, and says so
        rig.desk()->go(QString::fromStdString(rig.dir.filePath("state")));
        UPDRAFT_TRY(rig.desk()->folder()->state() == DiskFolder::Failed, 5000);
        UPDRAFT_COMPARE(rig.desk()->folder()->note(), DiskWords::reason("own"));
    }

    // A machine with one folder that has this many folders in it, and nothing else.
    struct Many
    {
        using M = files::Messages;

        M::Paged answer(std::uint32_t id) const
        {
            const M::Page& q = asked.at(id - 1);
            const bool there = q.look.folder == "/many";
            M::Paged out;

            out.id = id;
            out.total = out.all = there ? std::uint32_t(total) : 0;
            out.from = q.from;

            if (there && !q.near.empty())
            {
                out.at = std::uint32_t(std::stoi(q.near.substr(1)));
                out.from = out.at / q.count * q.count;
            }

            for (std::uint32_t i = out.from; there && i < out.total && out.items.size() < q.count; ++i)
            {
                files::Entry e;

                e.name = "f" + std::to_string(i);
                e.kind = files::Entry::Kind::Folder;

                out.items.push_back(e);
            }

            return out;
        }

        std::uint32_t ask(const M::Page& q)
        {
            asked.push_back(q);
            return std::uint32_t(asked.size());
        }

        template <class T>
        void answerAll(T take)
        {
            while (answered < asked.size())
            {
                take(answer(++answered));
            }
        }

        int total = 0;
        std::uint32_t answered = 0;
        std::vector<M::Page> asked;
    };

    // Pages come as one scrolls and go again, in both directions, and what was chosen and ticked stays.
    void aFolderOfAMillion()
    {
        Many many;

        many.total = 1'000'000;

        const auto ask = [&](const Many::M::Page& q)
        {
            return many.ask(q);
        };

        DiskFolder folder(ask);

        const auto answer = [&]
        {
            const auto take = [&](const Many::M::Paged& page)
            {
                REQUIRE(folder.take(page, {}));
            };

            many.answerAll(take);
        };

        const auto at = [&](int row)
        {
            return folder.data(folder.index(row), Qt::UserRole).toString();
        };

        folder.load("/many");
        REQUIRE(folder.state() == DiskFolder::Loading);
        answer();
        UPDRAFT_COMPARE(folder.rowCount(), 1'000'000);
        UPDRAFT_COMPARE(at(7), QString("f7"));
        folder.tick("f7");
        folder.choose("f8");

        for (int row = 0; row < 20'000; row += 30)
        {
            folder.watch(row, row + 40);
            answer();
            UPDRAFT_COMPARE(at(row), QString("f%1").arg(row));
            UPDRAFT_COMPARE(at(row + 40), QString("f%1").arg(row + 40));
            REQUIRE(folder.loaded() <= 9 * DiskFolder::kPage);
        }

        UPDRAFT_COMPARE(at(7), QString()); // gone since
        UPDRAFT_COMPARE(folder.picked().size(), 1U);
        UPDRAFT_COMPARE(folder.rowOf("f8"), 8);

        for (int row = 19'000; row >= 0; row -= 30)
        {
            folder.watch(row, row + 40);
            answer();
            UPDRAFT_COMPARE(at(row), QString("f%1").arg(row));
        }

        UPDRAFT_COMPARE(at(7), QString("f7"));

        // far away at once, by keyboard: it is chosen as soon as it is here
        folder.chooseRow(999'999);
        UPDRAFT_COMPARE(folder.rowOf(folder.chosen()), 999'999);
        answer();
        UPDRAFT_COMPARE(folder.chosen(), QString("f999999"));
        REQUIRE(!folder.whyNotAll().isEmpty());

        // it got shorter meanwhile
        many.total = 450;
        folder.load("/many");
        answer();
        UPDRAFT_COMPARE(folder.rowCount(), 450);
        UPDRAFT_COMPARE(at(449), QString("f449"));
        folder.tickAll();
        answer();
        UPDRAFT_COMPARE(folder.ticked(), 450);
        REQUIRE(folder.allTicked());
        folder.tickAll();
        UPDRAFT_COMPARE(folder.ticked(), 0);
    }

    void treeOfVeryManyFolders()
    {
        Many many;

        many.total = 3000;

        const auto ask = [&](const Many::M::Page& q)
        {
            return many.ask(q);
        };

        fleet_ui::DiskTree tree(ask);

        const auto answer = [&]
        {
            const auto take = [&](const Many::M::Paged& page)
            {
                REQUIRE(tree.take(page));
            };

            many.answerAll(take);
        };

        const auto at = [&](const QString& key)
        {
            return tree.rows()->rowOf(key);
        };

        files::Entry root;

        root.name = "/many";
        root.kind = files::Entry::Kind::Volume;

        tree.setRoots({ root });

        // where somebody is shows before anything of it is known, and what is around it comes
        tree.reveal("/many/f1500/in/deep");
        REQUIRE(at("/many/f1500/in/deep") == 3);
        answer();
        REQUIRE(at("/many/f1500/in/deep") > 50);
        REQUIRE((at("/many/f1499") > 0 && at("/many/f1501") > 0 && at("/many/f0") < 0));
        UPDRAFT_COMPARE(tree.rows()->rows().last()["text"].toString(), QString("1400 more"));

        // down to the end and up again: some come, some go
        for (int i = 0; i < 20 && at("/many/f2999") < 0; ++i)
        {
            tree.watch(tree.rows()->count() - 20, tree.rows()->count());
            answer();
            REQUIRE(tree.rows()->count() < 5 * fleet_ui::DiskTree::kPage);
        }

        REQUIRE((at("/many/f2999") > 0 && at("/many/f1499") < 0));
        REQUIRE(at("/many/f1500/in/deep") > 0); // where somebody is stays

        for (int i = 0; i < 20 && at("/many/f0") < 0; ++i)
        {
            tree.more(QString("/many") + u'\n' + u'<');
            answer();
            REQUIRE(tree.rows()->count() < 5 * fleet_ui::DiskTree::kPage);
        }

        REQUIRE((at("/many/f0") == 1 && at("/many/f2999") < 0));
        tree.toggle("/many");
        REQUIRE(tree.rows()->count() == 1);
    }

    // While a folder is searched for, only what was found is in the tree.
    void aFolderIsFoundInTheTree()
    {
        DiskQuickRig rig(true, true);
        fleet_ui::DiskDesk* desk = rig.desk();
        DiskFolder* folder = desk->folder();
        QQuickWindow* window = rig.c->w();

        rig.start(true);
        rig.look("");

        fleet_ui::DiskFinder* finder = desk->finder();

        rig.c->write("treeSearch", "LOGS");
        REQUIRE(finder->active());
        UPDRAFT_TRY(finder->rows()->rowOf(QString::fromStdString(rig.there("logs"))) > 0, 20000);
        QuickLook::snapBoth(window, "files-9-tree-found");
        UPDRAFT_TRY(rig.c->shown(("branch-" + rig.there("logs")).c_str()), 5000);
        REQUIRE(rig.c->click(("branch-" + rig.there("logs")).c_str()));
        UPDRAFT_TRY(folder->path().endsWith("/logs") && folder->state() == DiskFolder::Filled, 5000);
        REQUIRE(finder->active());
        rig.c->write("treeSearch", "no folder has this name");
        UPDRAFT_COMPARE(finder->text(), QString("no folder has this name"));
        rig.c->write("treeSearch", "");
        REQUIRE((!finder->active() && !finder->searching()));
        UPDRAFT_TRY(desk->tree()->rows()->rowOf(QString::fromStdString(rig.there())) == 0, 5000);
    }

    // The machine is asked once for a word, not for each letter, and of what it found only some is here.
    void foldersAreFound()
    {
        using M = Many::M;

        std::vector<std::string> sought;
        std::deque<std::pair<std::uint32_t, M::Page>> asked;
        std::uint32_t id = 0;
        int total = 0;

        const auto l1 = [&](const std::string& text)
        {
            sought.push_back(text);
            return ++id;
        };

        const auto l2 = [&](const M::Page& q)
        {
            asked.emplace_back(++id, q);
            return id;
        };

        fleet_ui::DiskFinder finder(
        {
            l1, l2,
        });

        const auto answer = [&]
        {
            while (!asked.empty())
            {
                const auto [number, q] = asked.front();
                M::Paged page;

                asked.pop_front();
                REQUIRE((q.look.found && q.look.folders));
                page.id = number;
                page.from = q.from;
                page.total = page.all = std::uint32_t(total);

                for (int i = int(q.from); i < total && i < int(q.from + q.count); ++i)
                {
                    files::Entry e;

                    e.name = "/srv/d" + std::to_string(10'000 + i) + "/log";
                    e.kind = files::Entry::Kind::Folder;

                    page.items.push_back(e);
                }

                REQUIRE(finder.take(page));
            }
        };

        const auto at = [&](const QString& key)
        {
            return finder.rows()->rowOf(key);
        };

        files::Entry root;

        root.name = "/";
        root.kind = files::Entry::Kind::Volume;

        finder.setRoots({ root });

        for (const char* typed : { "l", "lo", "log" })
        {
            finder.setText(typed);
        }

        REQUIRE((finder.active() && finder.searching() && sought.empty()));
        UPDRAFT_TRY(!sought.empty(), 5000);
        UPDRAFT_COMPARE(sought.size(), 1U);
        UPDRAFT_COMPARE(sought[0], std::string("log"));

        // Return doesn't wait, and asks for nothing that is asked for
        finder.begin();
        UPDRAFT_COMPARE(sought.size(), 1U);
        finder.setText("logs");
        finder.begin();
        UPDRAFT_COMPARE(sought.size(), 2U);

        const std::uint32_t search = id;

        total = 2;
        finder.found({ search - 1, 5, 1 }); // of the one before
        REQUIRE(asked.empty());
        finder.found({ search, 50, 2 });
        answer();
        UPDRAFT_COMPARE(finder.rows()->count(), 6); // the disk, srv, and two with a folder above each
        UPDRAFT_COMPARE(finder.rows()->rows()[0]["text"].toString(), QString("The disk"));
        UPDRAFT_COMPARE(finder.rows()->rows()[1]["sign"].toInt(), int(fleet_ui::DiskTree::Way));
        UPDRAFT_COMPARE(finder.rows()->rows()[3]["depth"].toInt(), 3);
        UPDRAFT_COMPARE(finder.rows()->rows()[3]["sign"].toInt(), int(fleet_ui::DiskTree::None));

        // more is found while that is on its way
        total = 1000;
        finder.found({ search, 500, 400 });
        finder.found({ search, 900, 1000 });
        answer();
        finder.searched(search, "");
        REQUIRE(!finder.searching());
        UPDRAFT_COMPARE(finder.state(), QString("1,000 found"));
        UPDRAFT_COMPARE(finder.rows()->rows().last()["text"].toString(), QString("800 more"));

        for (int i = 0; i < 10 && at("/srv/d10999/log") < 0; ++i)
        {
            finder.watch(finder.rows()->count() - 5, finder.rows()->count());
            answer();
            REQUIRE(finder.rows()->count() <= 2 * fleet_ui::DiskFinder::kHeld * fleet_ui::DiskFinder::kPage + 4);
        }

        REQUIRE((at("/srv/d10999/log") > 0 && at("/srv/d10000/log") < 0));
        finder.watch(0, 3);
        answer();
        REQUIRE((at("/srv/d10000/log") > 0 && at("/srv/d10999/log") < 0));

        // nothing, and back to the tree
        finder.setText("none");
        finder.begin();
        finder.searched(id, "");
        REQUIRE(finder.none());
        UPDRAFT_COMPARE(finder.rows()->count(), 0);
        finder.clear();
        REQUIRE((!finder.active() && !finder.searching() && !finder.none()));
        UPDRAFT_COMPARE(sought.size(), 3U); // it was over: there is nothing to end
    }

    // Every code that the library gives has a sentence.
    void everyReasonHasWords()
    {
        for (const char* code :
             {
                 "gone", "exists", "permission", "link", "special", "volume", "full", "not-empty", "not-folder",
                 "failed", "in-use", "name", "own", "not-listed", "system-folder", "path", "into-itself", "same",
                 "size", "disk", "hash", "protocol", "too-many", "links-left", "away", "unknown", "removed", "over",
                 "more", "files-off", "files-change-off", "cosign"
             })
        {
            REQUIRE_MESSAGE(DiskWords::reason(code).endsWith(u'.'), code);
        }
    }
};

UPDRAFT_CASE(TstDiskQuick, filesGoBothWaysAndAreChanged)
UPDRAFT_CASE(TstDiskQuick, whoMayOnlyLookCanGet)
UPDRAFT_CASE(TstDiskQuick, aFolderOfAMillion)
UPDRAFT_CASE(TstDiskQuick, treeOfVeryManyFolders)
UPDRAFT_CASE(TstDiskQuick, aFolderIsFoundInTheTree)
UPDRAFT_CASE(TstDiskQuick, foldersAreFound)
UPDRAFT_CASE(TstDiskQuick, everyReasonHasWords)
