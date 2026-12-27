// The packager without its window: a file goes in, what matters for it is asked, and a package or a signed release comes out.
#include "FakeGitHub.h"
#include "PackagerBench.h"

#include "updraft/base/Platform.h"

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

namespace
{

struct Bench : PackagerBench
{
    PackagerDesk desk;
    RecipeModel* recipe = desk.recipe();
    OutputModel* output = desk.output();

    Bench() { take(&desk); }

    void open(const QString& path) { PackagerBench::open(&desk, path); }

    void make(bool yes = true) { PackagerBench::make(&desk, yes); }

    int tone() const { return desk.messageTone(); }

    bool here()
    {
        recipe->setSystem(base::Platform::currentPlatformId());
        return recipe->recipe().platform == base::Platform::currentPlatformId();
    }

    QString package(const QString& start) const
    {
        return dir.filePath("out/" + start + '-' + QString::fromStdString(base::Platform::currentPlatformId()) +
                            ".upkg");
    }
};

} // namespace

class TstPackagerDesk
{
public:
    void aFileFillsItselfIn()
    {
        Bench b;
        b.open(b.put("notes.exe", ProgramSamples::windows(0x8664, 2, { "Acme Notes", "2.1.0", "Acme Ltd" })));
        auto* r = b.recipe;
        UPDRAFT_COMPARE(b.desk.what(), QString("Windows program"));
        UPDRAFT_COMPARE(b.desk.about(), QString("notes.exe · Acme Ltd"));
        UPDRAFT_COMPARE(r->name() + '|' + r->product() + '|' + r->version(), QString("Acme Notes|acme-notes|2.1.0"));
        UPDRAFT_COMPARE(r->usualFolder(), QString("C:\\Program Files\\Acme Notes"));
        UPDRAFT_COMPARE(r->offerText(), QString("Add to the Start menu"));
        REQUIRE((r->takesFolder() && !r->takesArguments() && !r->takesAttended() && !r->takesStart() &&
                 b.desk.notes().isEmpty()));
        UPDRAFT_COMPARE(b.desk.whyNot(), QString());

        r->setName("Better Notes"); // the ID follows, until it is typed itself
        UPDRAFT_COMPARE(r->product(), QString("better-notes"));
        r->setProduct("better-notes2");
        r->setName("Best");
        UPDRAFT_COMPARE(r->product(), QString("better-notes2"));
        r->setVersion("two");
        REQUIRE_MESSAGE(b.desk.whyNot().startsWith("Version: "), qPrintable(b.desk.whyNot()));
        b.desk.make();
        REQUIRE(!b.desk.busy());
    }

    void anInstallerNobodyKnowsNeedsAPerson()
    {
        Bench b;
        b.open(b.installer());
        auto* r = b.recipe;
        REQUIRE(
            (r->takesAttended() && r->attended() && r->takesArguments() && r->ways().size() == 2 && !r->takesFolder()));
        REQUIRE(b.desk.notes().contains("grant"));
        r->setWay(1); // or it is only a program after all
        REQUIRE((!r->takesAttended() && r->takesFolder()));
        REQUIRE(!b.desk.notes().contains("grant"));
        r->setWay(0);
        r->setSystem("windows9x-x86"); // its client always shows installers
        REQUIRE((!r->takesAttended() && !r->recipe().attended));
    }

    void everyFieldIsCheckedAsItIsTyped()
    {
        Bench b;
        b.open(b.script("tidy.sh"));
        auto* r = b.recipe;
        const auto at = [r](RecipeModel::Field f)
        {
            return r->problems()[f];
        };

        REQUIRE((r->version().isEmpty() && at(RecipeModel::Version).isEmpty())); // asked for, not complained about
        UPDRAFT_COMPARE(r->hints()[RecipeModel::Version], QString("Give it a version"));
        UPDRAFT_COMPARE(b.desk.whyNot(), QString("Version: Give it a version"));
        r->setVersion("1");
        r->setName("a/b");
        r->setProduct("two words");
        r->setFolder("somewhere");
        r->setArguments("--deep \"two");

        for (const auto f :
        {
            RecipeModel::Name, RecipeModel::Product, RecipeModel::Version, RecipeModel::Folder, RecipeModel::Arguments
        })
        {
            REQUIRE_MESSAGE(!at(f).isEmpty(), int(f));
        }

        REQUIRE(at(RecipeModel::Arguments).contains("quotation mark"));
        r->setVersion("1.0.0 ");
        r->setName("Tidy up");
        r->setProduct("tidy");
        r->setFolder("");
        r->setArguments("--deep \"two words\"");
        REQUIRE((r->recipe().arguments == std::vector<std::string>{ "--deep", "two words" }));
        UPDRAFT_COMPARE(r->problems().join(QString()), QString());
        UPDRAFT_COMPARE(b.desk.whyNot(), QString());

        auto* o = b.output;
        o->setFolder("out");
        REQUIRE((!o->folderProblem().isEmpty() && b.desk.whyNot().contains(o->folderProblem())));
        o->setFolder(b.dir.filePath("tidy.sh"));
        REQUIRE(o->folderProblem().contains("is a file"));
        o->setFolder("");
        REQUIRE((o->folderProblem().isEmpty() && b.desk.whyNot() == "Choose a folder"));
        o->setRelease(true);
        o->setPlace(OutputModel::GitHub);
        REQUIRE((o->repoProblem().isEmpty() && b.desk.whyNot().contains("owner/repo")));

        for (const char* bad : { "acme", "acme/", "acme/a b", "a/b/c" })
        {
            o->setRepo(bad);
            REQUIRE_MESSAGE(!o->repoProblem().isEmpty(), bad);
        }

        o->setRepo("acme/tidy");
        REQUIRE((o->repoProblem().isEmpty() && b.desk.whyNot().contains("token")));
        o->setToken("two words");
        REQUIRE((!o->tokenProblem().isEmpty() && b.desk.whyNot() == o->tokenProblem()));
        o->setToken("ghp_madeUp");
        UPDRAFT_COMPARE(b.desk.whyNot(), QString("Choose your approval key"));
    }

    void aPackageIsMadeAndReplacedOnlyWhenAsked()
    {
        Bench b;
        b.open(b.script(PackagerBench::kOurs));
        REQUIRE(b.here());
        UPDRAFT_COMPARE(b.recipe->hints()[RecipeModel::Version], QString("From its name"));
        UPDRAFT_COMPARE(b.desk.verb(), QString("Make package"));
        REQUIRE(b.desk.destination().startsWith("Saves in "));
        b.make();
        const QString file = b.package("tidy-up-1.2.0");
        REQUIRE_MESSAGE(QFileInfo::exists(file), qPrintable(b.desk.message()));
        REQUIRE((b.desk.message().endsWith("is ready.") && b.tone() == int(Tone::Success) && b.desk.canShow() &&
                 !b.desk.canRollOut()));
        b.desk.show();
        UPDRAFT_COMPARE(b.shown.value(0).toLocalFile(), b.dir.filePath("out"));

        REQUIRE(writeFile(file, "mine"));
        QSignalSpy asked(&b.desk, &PackagerDesk::asked);
        b.make(false);
        UPDRAFT_COMPARE(readAll(file), QByteArray("mine"));
        UPDRAFT_COMPARE(asked.size(), 1);
        b.desk.answer(true); // the question is gone
        REQUIRE(!b.desk.busy());
        b.make(true);
        UPDRAFT_COMPARE(asked.size(), 2);
        REQUIRE(readAll(file) != QByteArray("mine"));
    }

    // Old systems get gzip, which their own tools know too; the others zstd.
    void whatIsMadeSuitsItsSystem()
    {
        Bench b;
        b.open(b.script(PackagerBench::kOurs));
        REQUIRE(b.here());
        b.make();
        UPDRAFT_COMPARE(readAll(b.package("tidy-up-1.2.0")).first(4), QByteArray("\x28\xb5\x2f\xfd", 4));
        b.open(b.put("tidy 1.0.bat", "@echo off\r\n"));
        const QStringList systems = b.recipe->systems();
        b.recipe->setSystem("windows9x-x86");
        REQUIRE_MESSAGE(b.recipe->recipe().platform == "windows9x-x86", qPrintable(systems.join(", ")));
        b.make();
        REQUIRE_MESSAGE(b.desk.message().endsWith("is ready."), qPrintable(b.desk.message()));
        REQUIRE(QFileInfo::exists(
            b.dir.filePath("out/tidy-1.0.0-windows9x-x86.bat"))); // no packages there: it is run as it is
    }

    // The next version of the same thing starts with what was put right last time, says so, and lets go of it again.
    void correctionsAreRememberedForTheSameThing()
    {
        Bench b;
        auto* r = b.recipe;
        const auto change = [r]
        {
            r->setProduct("acme-thing");
            r->setArguments("--quiet");
            r->setAttended(false);
        };

        b.open(b.installer("3.0", "Thing Ltd"));
        UPDRAFT_COMPARE(r->lastTime(), QString());
        const QString suggested = r->product();
        change();
        b.desk.startOver(); // nothing was made of it: nothing is kept
        b.open(b.installer("3.0", "Thing Ltd"));
        UPDRAFT_COMPARE(r->product(), suggested);
        change();
        b.make();
        REQUIRE_MESSAGE(b.desk.message().endsWith("is ready."), qPrintable(b.desk.message()));

        b.open(b.installer("4.0", "Thing Ltd"));
        UPDRAFT_COMPARE(r->product() + '|' + r->arguments(), QString("acme-thing|--quiet"));
        REQUIRE((!r->attended() && r->version().startsWith("4.0")));
        UPDRAFT_COMPARE(r->lastTime(), QString("As last time: ID, arguments, who clicks."));
        b.open(b.installer("4.0", "Somebody Else")); // the same name from others is another thing
        UPDRAFT_COMPARE(r->product(), suggested);
        b.open(b.installer("4.0", "Thing Ltd"));
        r->useSuggestion();
        REQUIRE((r->product() == suggested && r->attended() && r->arguments().isEmpty() && r->lastTime().isEmpty()));
        b.make();
        b.open(b.installer("5.0", "Thing Ltd"));
        REQUIRE((r->product() == suggested && r->lastTime().isEmpty()));
    }

    void aReleaseIsSignedWithAKeyThatIsNotKept()
    {
        Bench b;
        b.open(b.script());
        auto* o = b.output;
        o->setRelease(true);
        UPDRAFT_COMPARE(b.desk.verb(), QString("Make release"));
        REQUIRE(!b.desk.whyNot().isEmpty());
        b.answers << b.dir.filePath("updates") << b.put("bad.key", "nonsense") << b.keyFile();
        o->chooseFolder();
        o->key()->choose(); // it is read when it is picked
        REQUIRE((!o->key()->problem().isEmpty() && b.desk.whyNot().contains("key")));
        b.desk.make();
        REQUIRE(!b.desk.busy());
        REQUIRE(!QFileInfo::exists(b.dir.filePath("updates/tidy")));
        o->key()->choose();
        UPDRAFT_COMPARE(b.asked, (QStringList{ "Update folder", "Approval key file", "Approval key file" }));
        const QString file = b.dir.filePath("release.key"), secret = QString::fromUtf8(readAll(file));
        REQUIRE(writeFile(file, "changed since")); // read again when it signs: nothing is started
        b.desk.make();
        REQUIRE((!b.desk.busy() && b.tone() == int(Tone::Danger) && !b.desk.message().isEmpty()));
        REQUIRE(writeFile(file, secret.toUtf8()));
        o->key()->setRemember(false);
        o->setNotes("Tidier.");
        REQUIRE(b.desk.destination().startsWith("Approves and saves in "));
        b.make();
        REQUIRE_MESSAGE(b.desk.message().contains("is approved"), qPrintable(b.desk.message()));
        b.settings.sync();
        const QByteArray kept = readAll(b.settings.fileName());
        REQUIRE((kept.contains("release.key") && !kept.contains(secret.toUtf8())));

        PackagerDesk again;
        again.setSettings(&b.settings);
        REQUIRE((again.output()->release() && again.output()->key()->key().path() == file.toStdString()));
    }

    void aKeyIsKeptWhenThatIsTicked()
    {
        struct Lasting : secret_store::MemoryStore
        {
            bool persistent() const override { return true; }
        };

        Bench b;
        keys::KeyRing::use(std::make_unique<keys::KeyRing>(std::make_shared<Lasting>(), std::string()));
        b.open(b.script());
        b.output->setRelease(true);
        b.output->setFolder(b.dir.filePath("updates"));
        b.output->key()->use(b.keyFile());
        REQUIRE(b.output->key()->mayRemember());
        REQUIRE(b.output->key()->remember());
        b.make();
        REQUIRE_MESSAGE(b.desk.message().contains("is approved"), qPrintable(b.desk.message()));
        REQUIRE((b.output->key()->saved() && !b.settings.contains("packager/key_file")));
    }

    // As a release on GitHub (a stand-in): it asks first. The token is asked for once and kept in the secret store, never in the settings.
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

        Bench b;
        b.desk.setGitHub(api);
        b.desk.offerRollouts();
        b.open(b.script());
        auto* o = b.output;
        o->setRelease(true);
        o->setPlace(OutputModel::GitHub);
        o->key()->use(b.keyFile());
        o->setRepo("acme/tidy");
        o->setToken("ghp_madeUp");
        UPDRAFT_COMPARE(b.desk.verb(), QString("Make release…"));
        UPDRAFT_COMPARE(b.desk.destination(), QString("Approves and publishes to GitHub acme/tidy"));
        b.desk.make();
        REQUIRE((!b.desk.busy() && b.desk.questionVerb() == "Publish" && b.desk.questionWords().contains("acme/tidy")));
        b.desk.answer(false);
        REQUIRE((!b.desk.busy() && gh.assetNames("acme", "tidy", "v1.0.0").empty() && o->token() == "ghp_madeUp"));
        b.make();
        REQUIRE_MESSAGE(b.desk.message().endsWith("is approved and on GitHub."), qPrintable(b.desk.message()));
        REQUIRE((o->token().isEmpty() && o->tokenSaved()));
        const auto names = gh.assetNames("acme", "tidy", "v1.0.0");
        UPDRAFT_COMPARE(names.size(), std::size_t(3));
        REQUIRE((names[0].starts_with("tidy-1.0.0-") && names[1] == "manifest.json" &&
                 names[2] == "manifest.json.sig")); // the manifest after its files
        b.settings.sync();
        const QByteArray kept = readAll(b.settings.fileName());
        REQUIRE((kept.contains("acme/tidy") && !kept.contains("ghp_madeUp")));
        UPDRAFT_COMPARE(keys::KeyRing::shared().githubToken(api), std::string("ghp_madeUp"));

        QSignalSpy wanted(&b.desk, &PackagerDesk::rolloutRequested);
        REQUIRE((b.desk.canRollOut() && !b.desk.canShow())); // a stand-in has no page
        b.recipe->setVersion("1.0.1");                       // the rollout is of what was made
        b.desk.rollOut();
        UPDRAFT_COMPARE(wanted.size(), 1);
        UPDRAFT_COMPARE(wanted[0][0].toString() + '|' + wanted[0][1].toString(), QString("tidy|1.0.0"));
        b.recipe->setVersion("1.0.0");
        b.make(); // that version is there already
        REQUIRE((b.tone() == int(Tone::Danger) && !b.desk.canRollOut()));
    }

    // The packager on its own: it is told which server, and keeps the address but never the token.
    void aFleetServerIsNamedAndItsTokenForgotten()
    {
        Bench b;
        b.open(b.script());
        auto* o = b.output;
        o->setRelease(true);
        o->setPlace(OutputModel::FleetServer);
        o->key()->use(b.keyFile());
        REQUIRE((o->onServer() && !o->inFolder() && !o->onGitHub() && !o->consoles()));
        REQUIRE((b.desk.whyNot().contains("address") && o->serverProblem().isEmpty()));

        for (const char* bad :
             { "ftp://fleet.example.com", "http://fleet.example.com", "https://me:pw@fleet.example.com" })
        {
            o->setServer(bad);
            REQUIRE_MESSAGE(!o->serverProblem().isEmpty(), bad);
        }

        o->setServer("https://fleet.example.com/");
        UPDRAFT_COMPARE(o->serverProblem(), QString());
        REQUIRE(b.desk.whyNot().contains("token"));
        o->setSession("made-up-token");
        o->setServer("fleet.example.com/");
        UPDRAFT_COMPARE(o->serverPlace().server, std::string("https://fleet.example.com"));
        o->setServer("https://fleet.example.com/");
        UPDRAFT_COMPARE(b.desk.whyNot(), QString());
        UPDRAFT_COMPARE(o->serverPlace().server, std::string("https://fleet.example.com"));
        UPDRAFT_COMPARE(b.desk.verb(), QString("Make release…"));
        b.desk.make(); // asks, and nothing is sent before the answer
        REQUIRE((!b.desk.busy() && b.desk.questionVerb() == "Publish" &&
                 b.desk.questionWords().contains("fleet.example.com")));
        b.desk.answer(false);
        REQUIRE(!b.desk.busy());
        o->remember(b.settings);
        b.settings.sync();
        const QByteArray kept = readAll(b.settings.fileName());
        REQUIRE((kept.contains("fleet.example.com") && !kept.contains("made-up-token")));
        OutputModel next;
        next.restore(b.settings);
        REQUIRE((next.onServer() && next.server() == "https://fleet.example.com/" && next.session().isEmpty()));
    }

    void whatCannotBePackagedSaysWhy()
    {
        Bench b;
        b.open(b.put("nothing.txt", ""));
        REQUIRE_MESSAGE(
            (b.desk.message().startsWith("nothing.txt can't be packaged: ") && b.desk.message().contains("empty")),
            qPrintable(b.desk.message()));
        REQUIRE((b.desk.stage() == PackagerDesk::Waiting && b.tone() == int(Tone::Danger)));
        b.open(b.script()); // and the next one starts afresh
        REQUIRE((b.desk.message().isEmpty() && b.desk.stage() == PackagerDesk::Filling));
        b.desk.startOver();
        REQUIRE((b.desk.stage() == PackagerDesk::Waiting && b.recipe->name().isEmpty() && b.desk.notes().isEmpty()));
    }

    void startingOverClearsWhatsNew()
    {
        Bench b;
        b.open(b.script());
        b.output->setRelease(true);
        b.output->setNotes("Tidier.");
        b.desk.startOver();
        REQUIRE((b.output->notes().isEmpty() && b.output->release())); // the rest is for the next one too
        b.output->setNotes("Typed early");
        b.open(b.script());
        UPDRAFT_COMPARE(b.output->notes(), QString());
    }

    void aFolderIsDropped()
    {
        Bench b;
        b.put("Kit 1.0/install.sh", PackagerBench::kScript);
        b.put("Kit 1.0/data.txt", "x");
        REQUIRE((!b.desk.takes({}) && !b.desk.takes({ QUrl("https://example.org/a.zip") })));
        b.desk.drop({ QUrl("https://example.org/a.zip") });
        REQUIRE(!b.desk.busy());
        const QUrl kit = QUrl::fromLocalFile(b.dir.filePath("Kit 1.0") + '/');
        REQUIRE(b.desk.takes({ kit }));
        QSignalSpy looked(&b.desk, &PackagerDesk::looked);
        b.desk.drop({ kit });
        REQUIRE(!b.desk.takes({ kit })); // one at a time
        REQUIRE(looked.wait(20000));
        REQUIRE(b.desk.about().startsWith("Kit 1.0"));
        UPDRAFT_COMPARE(b.desk.message(), QString());
        auto* r = b.recipe;
        REQUIRE((r->takesStart() && r->starts()[r->start()] == "install.sh" && r->takesArguments()));
        r->setStart(0);
        REQUIRE((r->recipe().start.empty() && !r->takesArguments()));
    }

    void ofSeveralOnlyOneIsTaken()
    {
        Bench b;
        const QUrl first = QUrl::fromLocalFile(b.script("one 1.0.sh")),
                   second = QUrl::fromLocalFile(b.script("two 1.0.sh"));
        QSignalSpy looked(&b.desk, &PackagerDesk::looked);
        b.desk.drop({ first, second });
        REQUIRE(looked.wait(20000));
        UPDRAFT_COMPARE(b.recipe->product(), QString("one"));
        REQUIRE_MESSAGE((b.desk.message().contains("Only one") && b.desk.message().endsWith("one 1.0.sh")),
                        qPrintable(b.desk.message()));
    }

    void makingTellsHowFarItIsAndCanBeStopped()
    {
        Bench b;
        std::string noise(24 << 20, '\0'); // enough to be stopped in

        unsigned x = 1;
        for (char& c : noise)
        {
            c = char((x = x * 1664525u + 1013904223u) >> 24);
        }

        b.put("Kit 1.0/noise.bin", noise);
        b.open(b.dir.filePath("Kit 1.0"));
        QSignalSpy finished(&b.desk, &PackagerDesk::finished);
        b.desk.make();
        REQUIRE((b.desk.stage() == PackagerDesk::Making && b.desk.progress() < 0 && b.desk.stoppable()));
        UPDRAFT_TRY(b.desk.progress() > 0, 20000);
        UPDRAFT_COMPARE(b.desk.step(), QString("Compressing"));
        b.desk.stop();
        REQUIRE((b.desk.step() == "Stopping" && !b.desk.stoppable()));
        REQUIRE(finished.wait(20000));
        REQUIRE((b.desk.stage() == PackagerDesk::Filling && b.desk.message().isEmpty()));
        REQUIRE(QDir(b.dir.filePath("out")).isEmpty(QDir::Files));
        b.make(); // and it can be started again
        REQUIRE(b.desk.message().endsWith("is ready."));
    }

    void workStopsWhenAsked()
    {
        int done = 0;
        std::atomic<bool> stopped{ false };
        const auto untilCancelled = [&](BackgroundJob* j)
        {
            return [&, j]
            {
                QElapsedTimer t;
                t.start();

                while (!j->cancelled() && t.elapsed() < 20000)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }

                stopped = j->cancelled();
                return std::function<void()>(
                    [&]
                    {
                        ++done;
                    });
            };
        };

        {
            BackgroundJob job;
            QSignalSpy finished(&job, &BackgroundJob::finished);
            REQUIRE(job.start(untilCancelled(&job)));
            REQUIRE(!job.start(
                []
                {
                    return std::function<void()>();
                })); // one at a time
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
        QSignalSpy committed(&upload, &BackgroundJob::committed), finished(&upload, &BackgroundJob::finished);
        std::atomic<bool> go{ false };
        REQUIRE(upload.start(
            [&]
            {
                REQUIRE(upload.commit());

                while (!go)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }

                return std::function<void()>(
                    [&]
                    {
                        ++done;
                    });
            }));
        REQUIRE(committed.wait(20000));
        upload.cancel();
        go = true;
        REQUIRE(finished.wait(20000));
        UPDRAFT_COMPARE(done, 1);
    }
};

UPDRAFT_CASE(TstPackagerDesk, aFileFillsItselfIn)
UPDRAFT_CASE(TstPackagerDesk, anInstallerNobodyKnowsNeedsAPerson)
UPDRAFT_CASE(TstPackagerDesk, everyFieldIsCheckedAsItIsTyped)
UPDRAFT_CASE(TstPackagerDesk, aPackageIsMadeAndReplacedOnlyWhenAsked)
UPDRAFT_CASE(TstPackagerDesk, whatIsMadeSuitsItsSystem)
UPDRAFT_CASE(TstPackagerDesk, correctionsAreRememberedForTheSameThing)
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
