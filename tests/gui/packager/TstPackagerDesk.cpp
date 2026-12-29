// The packager without its window: a file goes in, what matters for it is asked, and a package or a signed release
// comes out.
#include "PackagerBench.h"
#include "PackagerDeskBench.h"
#include "support/FakeGitHub.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QElapsedTimer>

using namespace updraft;
using packager_ui::OutputModel;
using packager_ui::RecipeModel;
using test::PackagerBench;
using test::PackagerDesk;
using test::readAll;
using test::writeFile;
using ui_style::BackgroundJob;
using ui_style::Tone;

class TstPackagerDesk
{
public:
    void aFileFillsItselfIn()
    {
        PackagerDeskBench bench;

        bench.open(bench.put("notes.exe", ProgramSamples::windows(0x8664, 2, { "Acme Notes", "2.1.0", "Acme Ltd" })));

        auto* recipe = bench.recipe;

        UPDRAFT_COMPARE(bench.desk.what(), QString("Windows program"));
        UPDRAFT_COMPARE(bench.desk.about(), QString("notes.exe · Acme Ltd"));
        UPDRAFT_COMPARE(recipe->name() + '|' + recipe->product() + '|' + recipe->version(),
                        QString("Acme Notes|acme-notes|2.1.0"));
        UPDRAFT_COMPARE(recipe->usualFolder(), QString("C:\\Program Files\\Acme Notes"));
        UPDRAFT_COMPARE(recipe->offerText(), QString("Add to the Start menu"));
        REQUIRE((recipe->takesFolder() && !recipe->takesArguments() && !recipe->takesAttended() &&
                 !recipe->takesStart() && bench.desk.notes().isEmpty()));
        UPDRAFT_COMPARE(bench.desk.whyNot(), QString());

        recipe->setName("Better Notes"); // the ID follows, until it is typed itself
        UPDRAFT_COMPARE(recipe->product(), QString("better-notes"));
        recipe->setProduct("better-notes2");
        recipe->setName("Best");
        UPDRAFT_COMPARE(recipe->product(), QString("better-notes2"));
        recipe->setVersion("two");
        REQUIRE_MESSAGE(bench.desk.whyNot().startsWith("Version: "), qPrintable(bench.desk.whyNot()));
        bench.desk.make();
        REQUIRE(!bench.desk.busy());
    }

    void anInstallerNobodyKnowsNeedsAPerson()
    {
        PackagerDeskBench bench;

        bench.open(bench.installer());

        auto* recipe = bench.recipe;

        REQUIRE((recipe->takesAttended() && recipe->attended() && recipe->takesArguments() &&
                 recipe->ways().size() == 2 && !recipe->takesFolder()));
        REQUIRE(bench.desk.notes().contains("grant"));
        recipe->setWay(1); // or it is only a program after all
        REQUIRE((!recipe->takesAttended() && recipe->takesFolder()));
        REQUIRE(!bench.desk.notes().contains("grant"));
        recipe->setWay(0);
        recipe->setSystem("windows9x-x86"); // its client always shows installers
        REQUIRE((!recipe->takesAttended() && !recipe->recipe().attended));
    }

    void everyFieldIsCheckedAsItIsTyped()
    {
        PackagerDeskBench bench;

        bench.open(bench.script("tidy.sh"));

        auto* recipe = bench.recipe;

        const auto at = [recipe](RecipeModel::Field f)
        {
            return recipe->problems()[f];
        };

        REQUIRE((recipe->version().isEmpty() && at(RecipeModel::Version).isEmpty())); // asked for, not complained about
        UPDRAFT_COMPARE(recipe->hints()[RecipeModel::Version], QString("Give it a version"));
        UPDRAFT_COMPARE(bench.desk.whyNot(), QString("Version: Give it a version"));
        recipe->setVersion("1");
        recipe->setName("a/b");
        recipe->setProduct("two words");
        recipe->setFolder("somewhere");
        recipe->setArguments("--deep \"two");

        for (const auto f :
        {
            RecipeModel::Name, RecipeModel::Product, RecipeModel::Version, RecipeModel::Folder, RecipeModel::Arguments
        })
        {
            REQUIRE_MESSAGE(!at(f).isEmpty(), int(f));
        }

        REQUIRE(at(RecipeModel::Arguments).contains("quotation mark"));
        recipe->setVersion("1.0.0 ");
        recipe->setName("Tidy up");
        recipe->setProduct("tidy");
        recipe->setFolder("");
        recipe->setArguments("--deep \"two words\"");
        REQUIRE((recipe->recipe().arguments == std::vector<std::string>{ "--deep", "two words" }));
        UPDRAFT_COMPARE(recipe->problems().join(QString()), QString());
        UPDRAFT_COMPARE(bench.desk.whyNot(), QString());

        auto* output = bench.output;

        output->setFolder("out");
        REQUIRE((!output->folderProblem().isEmpty() && bench.desk.whyNot().contains(output->folderProblem())));
        output->setFolder(bench.dir.filePath("tidy.sh"));
        REQUIRE(output->folderProblem().contains("is a file"));
        output->setFolder("");
        REQUIRE((output->folderProblem().isEmpty() && bench.desk.whyNot() == "Choose a folder"));
        output->setRelease(true);
        output->setPlace(OutputModel::GitHub);
        REQUIRE((output->repoProblem().isEmpty() && bench.desk.whyNot().contains("owner/repo")));

        for (const char* bad : { "acme", "acme/", "acme/a b", "a/b/c" })
        {
            output->setRepo(bad);
            REQUIRE_MESSAGE(!output->repoProblem().isEmpty(), bad);
        }

        output->setRepo("acme/tidy");
        REQUIRE((output->repoProblem().isEmpty() && bench.desk.whyNot().contains("token")));
        output->setToken("two words");
        REQUIRE((!output->tokenProblem().isEmpty() && bench.desk.whyNot() == output->tokenProblem()));
        output->setToken("ghp_madeUp");
        UPDRAFT_COMPARE(bench.desk.whyNot(), QString("Choose your approval key"));
    }

    void aPackageIsMadeAndReplacedOnlyWhenAsked()
    {
        PackagerDeskBench bench;

        bench.open(bench.script(PackagerBench::kOurs));
        REQUIRE(bench.here());
        UPDRAFT_COMPARE(bench.recipe->hints()[RecipeModel::Version], QString("From its name"));
        UPDRAFT_COMPARE(bench.desk.verb(), QString("Make package"));
        REQUIRE(bench.desk.destination().startsWith("Saves in "));
        bench.make();

        const QString file = bench.package("tidy-up-1.2.0");

        REQUIRE_MESSAGE(QFileInfo::exists(file), qPrintable(bench.desk.message()));
        REQUIRE((bench.desk.message().endsWith("is ready.") && bench.tone() == int(Tone::Success) &&
                 bench.desk.canShow() && !bench.desk.canRollOut()));
        bench.desk.show();
        UPDRAFT_COMPARE(bench.shown.value(0).toLocalFile(), bench.dir.filePath("out"));

        REQUIRE(writeFile(file, "mine"));

        QSignalSpy asked(&bench.desk, &PackagerDesk::asked);

        bench.make(false);
        UPDRAFT_COMPARE(readAll(file), QByteArray("mine"));
        UPDRAFT_COMPARE(asked.size(), 1);
        bench.desk.answer(true); // the question is gone
        REQUIRE(!bench.desk.busy());
        bench.make(true);
        UPDRAFT_COMPARE(asked.size(), 2);
        REQUIRE(readAll(file) != QByteArray("mine"));
    }

    // Old systems get gzip, which their own tools know too; the others zstd.
    void whatIsMadeSuitsItsSystem()
    {
        PackagerDeskBench bench;

        bench.open(bench.script(PackagerBench::kOurs));
        REQUIRE(bench.here());
        bench.make();
        UPDRAFT_COMPARE(readAll(bench.package("tidy-up-1.2.0")).first(4), QByteArray("\x28\xb5\x2f\xfd", 4));
        bench.open(bench.put("tidy 1.0.bat", "@echo off\r\n"));

        const QStringList systems = bench.recipe->systems();

        bench.recipe->setSystem("windows9x-x86");
        REQUIRE_MESSAGE(bench.recipe->recipe().platform == "windows9x-x86", qPrintable(systems.join(", ")));
        bench.make();
        REQUIRE_MESSAGE(bench.desk.message().endsWith("is ready."), qPrintable(bench.desk.message()));
        REQUIRE(QFileInfo::exists(
            bench.dir.filePath("out/tidy-1.0.0-windows9x-x86.bat"))); // no packages there: it is run as it is
    }

    // The next version of the same thing starts with what was put right last time, says so, and lets go of it again.
    void correctionsAreRememberedForTheSameThing()
    {
        PackagerDeskBench bench;
        auto* recipe = bench.recipe;

        const auto change = [recipe]
        {
            recipe->setProduct("acme-thing");
            recipe->setArguments("--quiet");
            recipe->setAttended(false);
        };

        bench.open(bench.installer("3.0", "Thing Ltd"));
        UPDRAFT_COMPARE(recipe->lastTime(), QString());

        const QString suggested = recipe->product();

        change();
        bench.desk.startOver(); // nothing was made of it: nothing is kept
        bench.open(bench.installer("3.0", "Thing Ltd"));
        UPDRAFT_COMPARE(recipe->product(), suggested);
        change();
        bench.make();
        REQUIRE_MESSAGE(bench.desk.message().endsWith("is ready."), qPrintable(bench.desk.message()));

        bench.open(bench.installer("4.0", "Thing Ltd"));
        UPDRAFT_COMPARE(recipe->product() + '|' + recipe->arguments(), QString("acme-thing|--quiet"));
        REQUIRE((!recipe->attended() && recipe->version().startsWith("4.0")));
        UPDRAFT_COMPARE(recipe->lastTime(), QString("As last time: ID, arguments, who clicks."));
        bench.open(bench.installer("4.0", "Somebody Else")); // the same name from others is another thing
        UPDRAFT_COMPARE(recipe->product(), suggested);
        bench.open(bench.installer("4.0", "Thing Ltd"));
        recipe->useSuggestion();
        REQUIRE((recipe->product() == suggested && recipe->attended() && recipe->arguments().isEmpty() &&
                 recipe->lastTime().isEmpty()));
        bench.make();
        bench.open(bench.installer("5.0", "Thing Ltd"));
        REQUIRE((recipe->product() == suggested && recipe->lastTime().isEmpty()));
    }

    // What is made and who it is from are asked for once; the next version starts with them.
    void anInstallerWithoutUpdraftIsChosenAndRemembered()
    {
        PackagerDeskBench bench;

        REQUIRE((writeFile(bench.dir.filePath("Kit/kit.sh"), "#!/bin/sh\n")));
        bench.open(bench.dir.filePath("Kit"));

        auto* recipe = bench.recipe;

        recipe->setSystem("linux-x64");
        REQUIRE((!recipe->takesPublisher() && !recipe->takesOpens()));
        recipe->setWay(int(recipe->ways().indexOf("Debian package (.deb)")));
        REQUIRE((recipe->takesPublisher() && recipe->takesOpens() && recipe->takesFolder() && !recipe->takesStart()));
        UPDRAFT_COMPARE(recipe->openable().join('|'), QString("Nothing|kit.sh"));
        UPDRAFT_COMPARE(recipe->opens(), 1);
        recipe->setVersion("1.0.0");
        UPDRAFT_COMPARE(bench.desk.whyNot(), QString("Publisher: Say who it is from"));
        UPDRAFT_COMPARE(recipe->problems()[RecipeModel::Publisher], QString()); // asked for, not complained about
        recipe->setPublisher("Acme");
        UPDRAFT_COMPARE(bench.desk.verb(), QString("Make installer"));

        bench.output->setRelease(true);
        REQUIRE_MESSAGE(bench.desk.whyNot().startsWith("Agents take no .deb"), qPrintable(bench.desk.whyNot()));
        bench.output->setRelease(false);
        bench.output->setFolder(bench.dir.filePath("out"));
        UPDRAFT_COMPARE(bench.desk.whyNot(), QString());
        bench.make();
        REQUIRE_MESSAGE(bench.desk.message().endsWith("is ready."), qPrintable(bench.desk.message()));

        bench.open(bench.dir.filePath("Kit"));
        UPDRAFT_COMPARE(recipe->lastTime(), QString("As last time: what is made, publisher."));
        REQUIRE((recipe->recipe().way == packager::Recipe::Way::Deb && recipe->recipe().platform == "linux-x64"));
        UPDRAFT_COMPARE(recipe->publisher(), QString("Acme"));
        recipe->useSuggestion();
        REQUIRE((recipe->way() == 0 && recipe->publisher().isEmpty()));
    }

    void aReleaseIsSignedWithAKeyThatIsNotKept()
    {
        PackagerDeskBench bench;

        bench.open(bench.script());

        auto* output = bench.output;

        output->setRelease(true);
        UPDRAFT_COMPARE(bench.desk.verb(), QString("Make release"));
        REQUIRE(!bench.desk.whyNot().isEmpty());
        bench.answers << bench.dir.filePath("updates") << bench.put("bad.key", "nonsense") << bench.keyFile();
        output->chooseFolder();
        output->key()->choose(); // it is read when it is picked
        REQUIRE((!output->key()->problem().isEmpty() && bench.desk.whyNot().contains("key")));
        bench.desk.make();
        REQUIRE(!bench.desk.busy());
        REQUIRE(!QFileInfo::exists(bench.dir.filePath("updates/tidy")));
        output->key()->choose();
        UPDRAFT_COMPARE(bench.asked, (QStringList{ "Update folder", "Approval key file", "Approval key file" }));

        const QString file = bench.dir.filePath("release.key");
        const QString secret = QString::fromUtf8(readAll(file));

        REQUIRE(writeFile(file, "changed since")); // read again when it signs: nothing is started
        bench.desk.make();
        REQUIRE((!bench.desk.busy() && bench.tone() == int(Tone::Danger) && !bench.desk.message().isEmpty()));
        REQUIRE(writeFile(file, secret.toUtf8()));
        output->key()->setRemember(false);
        output->setNotes("Tidier.");
        REQUIRE(bench.desk.destination().startsWith("Approves and saves in "));
        bench.make();
        REQUIRE_MESSAGE(bench.desk.message().contains("is approved"), qPrintable(bench.desk.message()));
        bench.settings.sync();

        const QByteArray kept = readAll(bench.settings.fileName());

        REQUIRE((kept.contains("release.key") && !kept.contains(secret.toUtf8())));

        PackagerDesk again;

        again.setSettings(&bench.settings);
        REQUIRE((again.output()->release() && again.output()->key()->key().path() == file.toStdString()));
    }

    void aKeyIsKeptWhenThatIsTicked()
    {
        struct Lasting : secret_store::MemoryStore
        {
            bool persistent() const override { return true; }
        };

        PackagerDeskBench bench;

        keys::KeyRing::use(std::make_unique<keys::KeyRing>(std::make_shared<Lasting>(), std::string()));
        bench.open(bench.script());
        bench.output->setRelease(true);
        bench.output->setFolder(bench.dir.filePath("updates"));
        bench.output->key()->use(bench.keyFile());
        REQUIRE(bench.output->key()->mayRemember());
        REQUIRE(bench.output->key()->remember());
        bench.make();
        REQUIRE_MESSAGE(bench.desk.message().contains("is approved"), qPrintable(bench.desk.message()));
        REQUIRE((bench.output->key()->saved() && !bench.settings.contains("packager/key_file")));
    }

    // As a release on GitHub (a stand-in): it asks first. The token is asked for once and kept in the secret store,
    // never in the settings.
    void aReleaseGoesToGitHub()
    {
        test::FakeGitHub gh;

        REQUIRE(gh.start());
        gh.requiredToken = "ghp_madeUp";

        std::string api = gh.baseUrl().toString();

        while (api.ends_with('/'))
        {
            api.pop_back();
        }

        PackagerDeskBench bench;

        bench.desk.setGitHub(api);
        bench.desk.offerRollouts();
        bench.open(bench.script());

        auto* output = bench.output;

        output->setRelease(true);
        output->setPlace(OutputModel::GitHub);
        output->key()->use(bench.keyFile());
        output->setRepo("acme/tidy");
        output->setToken("ghp_madeUp");
        UPDRAFT_COMPARE(bench.desk.verb(), QString("Make release…"));
        UPDRAFT_COMPARE(bench.desk.destination(), QString("Approves and publishes to GitHub acme/tidy"));
        bench.desk.make();
        REQUIRE((!bench.desk.busy() && bench.desk.questionVerb() == "Publish" &&
                 bench.desk.questionWords().contains("acme/tidy")));
        bench.desk.answer(false);
        REQUIRE(
            (!bench.desk.busy() && gh.assetNames("acme", "tidy", "v1.0.0").empty() && output->token() == "ghp_madeUp"));
        bench.make();
        REQUIRE_MESSAGE(bench.desk.message().endsWith("is approved and on GitHub."), qPrintable(bench.desk.message()));
        REQUIRE((output->token().isEmpty() && output->tokenSaved()));

        const auto names = gh.assetNames("acme", "tidy", "v1.0.0");

        UPDRAFT_COMPARE(names.size(), std::size_t(3));
        REQUIRE((names[0].starts_with("tidy-1.0.0-") && names[1] == "manifest.json" &&
                 names[2] == "manifest.json.sig")); // the manifest after its files
        bench.settings.sync();

        const QByteArray kept = readAll(bench.settings.fileName());

        REQUIRE((kept.contains("acme/tidy") && !kept.contains("ghp_madeUp")));
        UPDRAFT_COMPARE(keys::KeyRing::shared().githubToken(api), std::string("ghp_madeUp"));

        QSignalSpy wanted(&bench.desk, &PackagerDesk::rolloutRequested);

        REQUIRE((bench.desk.canRollOut() && !bench.desk.canShow())); // a stand-in has no page
        bench.recipe->setVersion("1.0.1");                           // the rollout is of what was made
        bench.desk.rollOut();
        UPDRAFT_COMPARE(wanted.size(), 1);
        UPDRAFT_COMPARE(wanted[0][0].toString() + '|' + wanted[0][1].toString(), QString("tidy|1.0.0"));
        bench.recipe->setVersion("1.0.0");
        bench.make(); // that version is there already
        REQUIRE((bench.tone() == int(Tone::Danger) && !bench.desk.canRollOut()));
    }

    // The packager on its own: it is told which server, and keeps the address but never the token.
    void aFleetServerIsNamedAndItsTokenForgotten()
    {
        PackagerDeskBench bench;

        bench.open(bench.script());

        auto* output = bench.output;

        output->setRelease(true);
        output->setPlace(OutputModel::FleetServer);
        output->key()->use(bench.keyFile());
        REQUIRE((output->onServer() && !output->inFolder() && !output->onGitHub() && !output->consoles()));
        REQUIRE((bench.desk.whyNot().contains("address") && output->serverProblem().isEmpty()));

        for (const char* bad :
             { "ftp://fleet.example.com", "http://fleet.example.com", "https://me:pw@fleet.example.com" })
        {
            output->setServer(bad);
            REQUIRE_MESSAGE(!output->serverProblem().isEmpty(), bad);
        }

        output->setServer("https://fleet.example.com/");
        UPDRAFT_COMPARE(output->serverProblem(), QString());
        REQUIRE(bench.desk.whyNot().contains("token"));
        output->setSession("made-up-token");
        output->setServer("fleet.example.com/");
        UPDRAFT_COMPARE(output->serverPlace().server, std::string("https://fleet.example.com"));
        output->setServer("https://fleet.example.com/");
        UPDRAFT_COMPARE(bench.desk.whyNot(), QString());
        UPDRAFT_COMPARE(output->serverPlace().server, std::string("https://fleet.example.com"));
        UPDRAFT_COMPARE(bench.desk.verb(), QString("Make release…"));
        bench.desk.make(); // asks, and nothing is sent before the answer
        REQUIRE((!bench.desk.busy() && bench.desk.questionVerb() == "Publish" &&
                 bench.desk.questionWords().contains("fleet.example.com")));
        bench.desk.answer(false);
        REQUIRE(!bench.desk.busy());
        output->remember(bench.settings);
        bench.settings.sync();

        const QByteArray kept = readAll(bench.settings.fileName());

        REQUIRE((kept.contains("fleet.example.com") && !kept.contains("made-up-token")));

        OutputModel next;

        next.restore(bench.settings);
        REQUIRE((next.onServer() && next.server() == "https://fleet.example.com/" && next.session().isEmpty()));
    }

    void whatCannotBePackagedSaysWhy()
    {
        PackagerDeskBench bench;

        bench.open(bench.put("nothing.txt", ""));
        REQUIRE_MESSAGE((bench.desk.message().startsWith("nothing.txt can't be packaged: ") &&
                         bench.desk.message().contains("empty")),
                        qPrintable(bench.desk.message()));
        REQUIRE((bench.desk.stage() == PackagerDesk::Waiting && bench.tone() == int(Tone::Danger)));
        bench.open(bench.script()); // and the next one starts afresh
        REQUIRE((bench.desk.message().isEmpty() && bench.desk.stage() == PackagerDesk::Filling));
        bench.desk.startOver();
        REQUIRE((bench.desk.stage() == PackagerDesk::Waiting && bench.recipe->name().isEmpty() &&
                 bench.desk.notes().isEmpty()));
    }

    void startingOverClearsWhatsNew()
    {
        PackagerDeskBench bench;

        bench.open(bench.script());
        bench.output->setRelease(true);
        bench.output->setNotes("Tidier.");
        bench.desk.startOver();
        REQUIRE((bench.output->notes().isEmpty() && bench.output->release())); // the rest is for the next one too
        bench.output->setNotes("Typed early");
        bench.open(bench.script());
        UPDRAFT_COMPARE(bench.output->notes(), QString());
    }

    void aFolderIsDropped()
    {
        PackagerDeskBench bench;

        bench.put("Kit 1.0/install.sh", PackagerBench::kScript);
        bench.put("Kit 1.0/data.txt", "x");
        REQUIRE((!bench.desk.takes({}) && !bench.desk.takes({ QUrl("https://example.org/a.zip") })));
        bench.desk.drop({ QUrl("https://example.org/a.zip") });
        REQUIRE(!bench.desk.busy());

        const QUrl kit = QUrl::fromLocalFile(bench.dir.filePath("Kit 1.0") + '/');

        REQUIRE(bench.desk.takes({ kit }));

        QSignalSpy looked(&bench.desk, &PackagerDesk::looked);

        bench.desk.drop({ kit });
        REQUIRE(!bench.desk.takes({ kit })); // one at a time
        REQUIRE(looked.wait(20000));
        REQUIRE(bench.desk.about().startsWith("Kit 1.0"));
        UPDRAFT_COMPARE(bench.desk.message(), QString());

        auto* recipe = bench.recipe;

        REQUIRE(
            (recipe->takesStart() && recipe->starts()[recipe->start()] == "install.sh" && recipe->takesArguments()));
        recipe->setStart(0);
        REQUIRE((recipe->recipe().start.empty() && !recipe->takesArguments()));
    }

    void ofSeveralOnlyOneIsTaken()
    {
        PackagerDeskBench bench;
        const QUrl first = QUrl::fromLocalFile(bench.script("one 1.0.sh"));
        const QUrl second = QUrl::fromLocalFile(bench.script("two 1.0.sh"));
        QSignalSpy looked(&bench.desk, &PackagerDesk::looked);

        bench.desk.drop({ first, second });
        REQUIRE(looked.wait(20000));
        UPDRAFT_COMPARE(bench.recipe->product(), QString("one"));
        REQUIRE_MESSAGE((bench.desk.message().contains("Only one") && bench.desk.message().endsWith("one 1.0.sh")),
                        qPrintable(bench.desk.message()));
    }

    void makingTellsHowFarItIsAndCanBeStopped()
    {
        PackagerDeskBench bench;
        std::string noise(24 << 20, '\0'); // enough to be stopped in

        unsigned x = 1;
        for (char& c : noise)
        {
            c = char((x = x * 1664525u + 1013904223u) >> 24);
        }

        bench.put("Kit 1.0/noise.bin", noise);
        bench.open(bench.dir.filePath("Kit 1.0"));

        QSignalSpy finished(&bench.desk, &PackagerDesk::finished);
        QString during; // the step that first said how far it is

        // Stopped from the signal: on a busy computer all of the work can be over before a test that polls looks again
        const auto stopOnce = [&]
        {
            if (!during.isEmpty() || bench.desk.progress() <= 0)
            {
                return;
            }

            during = bench.desk.step();
            bench.desk.stop();
            CHECK((bench.desk.step() == "Stopping" && !bench.desk.stoppable()));
        };

        QObject::connect(&bench.desk, &PackagerDesk::progressChanged, &bench.desk, stopOnce);
        bench.desk.make();
        REQUIRE((bench.desk.stage() == PackagerDesk::Making && bench.desk.progress() < 0 && bench.desk.stoppable()));
        REQUIRE((!finished.isEmpty() || finished.wait(20000)));
        UPDRAFT_COMPARE(during, QString("Compressing"));
        REQUIRE((bench.desk.progress() < 0 && bench.desk.step().isEmpty()));
        REQUIRE(bench.desk.stage() == PackagerDesk::Filling);

        // stopped, or it was too late for that and what is there is said
        const bool nothing = QDir(bench.dir.filePath("out")).isEmpty(QDir::Files);

        REQUIRE_MESSAGE(bench.desk.message().isEmpty() == nothing, qPrintable(bench.desk.message()));
        bench.make(); // and it can be started again
        REQUIRE(bench.desk.message().endsWith("is ready."));
    }

    void workStopsWhenAsked()
    {
        int done = 0;
        std::atomic<bool> stopped{ false };

        const auto untilCancelled = [&](BackgroundJob* j)
        {
            return [&, j]
            {
                QElapsedTimer timer;

                timer.start();

                while (!j->cancelled() && timer.elapsed() < 20000)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }

                stopped = j->cancelled();

                const auto countDone = [&]
                {
                    ++done;
                };

                return std::function<void()>(countDone);
            };
        };

        {
            BackgroundJob job;
            QSignalSpy finished(&job, &BackgroundJob::finished);

            REQUIRE(job.start(untilCancelled(&job)));

            const auto err = []
            {
                return std::function<void()>();
            };

            REQUIRE(!job.start(err)); // one at a time
            job.cancel();
            REQUIRE(finished.wait(20000));
            REQUIRE((stopped && !job.running()));
            stopped = false;
            REQUIRE(job.start(untilCancelled(&job)));
        } // the window closes meanwhile

        REQUIRE(stopped);
        QCoreApplication::processEvents();
        UPDRAFT_COMPARE(done, 0);

        BackgroundJob upload; // past the point of no return: it is finished, and said
        QSignalSpy committed(&upload, &BackgroundJob::committed);
        QSignalSpy finished(&upload, &BackgroundJob::finished);
        std::atomic<bool> go{ false };

        const auto waitForGo = [&]
        {
            REQUIRE(upload.commit());

            while (!go)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }

            const auto countDoneNow = [&]
            {
                ++done;
            };

            return std::function<void()>(countDoneNow);
        };

        REQUIRE(upload.start(waitForGo));
        REQUIRE(committed.wait(20000));
        upload.cancel();
        go = true;
        REQUIRE(finished.wait(20000));
        UPDRAFT_COMPARE(done, 1);

        // cancelled, but what it makes was there before it looked
        const auto makeAnyway = [&]
        {
            while (!upload.cancelled())
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }

            upload.keep();

            const auto countKept = [&]
            {
                ++done;
            };

            return std::function<void()>(countKept);
        };

        REQUIRE(upload.start(makeAnyway));
        upload.cancel();
        REQUIRE(finished.wait(20000));
        UPDRAFT_COMPARE(done, 2);
    }
};

UPDRAFT_CASE(TstPackagerDesk, aFileFillsItselfIn)
UPDRAFT_CASE(TstPackagerDesk, anInstallerNobodyKnowsNeedsAPerson)
UPDRAFT_CASE(TstPackagerDesk, everyFieldIsCheckedAsItIsTyped)
UPDRAFT_CASE(TstPackagerDesk, aPackageIsMadeAndReplacedOnlyWhenAsked)
UPDRAFT_CASE(TstPackagerDesk, whatIsMadeSuitsItsSystem)
UPDRAFT_CASE(TstPackagerDesk, correctionsAreRememberedForTheSameThing)
UPDRAFT_CASE(TstPackagerDesk, anInstallerWithoutUpdraftIsChosenAndRemembered)
UPDRAFT_CASE(TstPackagerDesk, aReleaseIsSignedWithAKeyThatIsNotKept)
UPDRAFT_CASE(TstPackagerDesk, aKeyIsKeptWhenThatIsTicked)
UPDRAFT_CASE(TstPackagerDesk, aReleaseGoesToGitHub)
UPDRAFT_CASE(TstPackagerDesk, aFleetServerIsNamedAndItsTokenForgotten)
UPDRAFT_CASE(TstPackagerDesk, whatCannotBePackagedSaysWhy)
UPDRAFT_CASE(TstPackagerDesk, startingOverClearsWhatsNew)
UPDRAFT_CASE(TstPackagerDesk, aFolderIsDropped)
UPDRAFT_CASE(TstPackagerDesk, ofSeveralOnlyOneIsTaken)
UPDRAFT_CASE(TstPackagerDesk, makingTellsHowFarItIsAndCanBeStopped)
UPDRAFT_CASE(TstPackagerDesk, workStopsWhenAsked)
