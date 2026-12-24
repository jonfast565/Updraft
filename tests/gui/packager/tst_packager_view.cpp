// The packager's widgets, which the console's old window still shows; they go with it. The new screen: tst_packager_ui.
// UPDRAFT_SCREENSHOTS=<dir> also saves it in light and dark mode.
#include "../support/Snap.h"
#include "FakeGitHub.h"
#include "ProgramSamples.h"
#include "QtTestUtil.h"
#include "Test.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Platform.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/packager_ui/PackagerView.h"
#include "updraft/ui_style/Theme.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QMimeData>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QVBoxLayout>

using namespace updraft;
using ui_style::BackgroundJob;
using packager_ui::PackagerView;
using test::readAll;
using test::writeFile;

namespace {

QPalette darkPalette()
{
    QPalette p;
    p.setColor(QPalette::Window, QColor(0x1e, 0x1e, 0x1e));
    p.setColor(QPalette::WindowText, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Base, QColor(0x19, 0x19, 0x19));
    p.setColor(QPalette::Text, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Button, QColor(0x2a, 0x2a, 0x2a));
    p.setColor(QPalette::ButtonText, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::PlaceholderText, QColor(0x9c, 0x9c, 0x9c));
    return p;
}

// The screen in a window of its own, as the app shows it.
struct Bench {
    QTemporaryDir dir;
    QWidget window;
    PackagerView *view = new PackagerView;

    Bench()
    {
        auto *l = new QVBoxLayout(&window);
        l->setContentsMargins(20, 16, 20, 16);
        l->addWidget(view);
        window.resize(640, 680);
        window.setStyleSheet(ui_style::styleSheet(window.palette()));
        window.show();
        view->output()->folderEdit()->setPath(dir.filePath("out"));
    }
    QString put(const QString &name, const std::string &bytes) const
    {
        REQUIRE(writeFile(dir.filePath(name), QByteArray::fromStdString(bytes)));
        return dir.filePath(name);
    }
    void open(const QString &path)
    {
        QSignalSpy looked(view, &PackagerView::looked);
        view->open(path);
        REQUIRE((view->busy() && !view->makeButton()->isVisible() && view->cancelButton()->isVisible()));
        REQUIRE(looked.wait(20000));
    }
    void make()
    {
        REQUIRE_MESSAGE(view->makeButton()->isEnabled(), qPrintable(view->hint()->text()));
        QSignalSpy finished(view->findChild<BackgroundJob *>(), &BackgroundJob::finished);
        view->makeButton()->click();
        REQUIRE(finished.wait(60000));
        while (view->busy()) REQUIRE(finished.wait(60000));   // asked, and started again
    }
    void snap(const QString &name)
    {
        test::snap(&window, name);
        const QPalette light = qApp->palette();
        qApp->setPalette(darkPalette());
        window.setStyleSheet(ui_style::styleSheet(darkPalette()));
        test::snap(&window, name + "-dark");
        qApp->setPalette(light);
        window.setStyleSheet(ui_style::styleSheet(light));
    }
};

const std::string kScript = "#!/bin/sh\nexit 0\n";

} // namespace

class TstPackagerView {
public:
    void aFileFillsItselfIn()
    {
        Bench b;
        b.snap("packager-old-1-drop");
        b.open(b.put("notes.exe", ProgramSamples::windows(0x8664, 2, {"Acme Notes", "2.1.0", "Acme Ltd"})));
        const auto *f = b.view->form();
        UPDRAFT_COMPARE(b.view->headline()->text(), QString("Windows program"));
        UPDRAFT_COMPARE(f->name()->text() + '|' + f->product()->text() + '|' + f->version()->text(), QString("Acme Notes|acme-notes|2.1.0"));
        UPDRAFT_COMPARE(f->folder()->placeholderText(), QString("C:\\Program Files\\Acme Notes"));
        UPDRAFT_COMPARE(f->offer()->text(), QString("Add to the Start menu"));
        REQUIRE((f->folder()->isVisible() && f->offer()->isVisible()));
        REQUIRE((!f->arguments()->isVisible() && !f->attended()->isVisible() && !f->start()->isVisible() && !b.view->notes()->isVisible()));
        REQUIRE(b.view->makeButton()->isEnabled());
        b.view->output()->folderEdit()->setPath("/Users/Shared/Packages");
        b.snap("packager-old-2-program");

        f->name()->selectAll();
        QTest::keyClicks(f->name(), "Better Notes");   // the ID follows, until it is typed itself
        UPDRAFT_COMPARE(f->product()->text(), QString("better-notes"));
        QTest::keyClicks(f->product(), "2");
        f->name()->selectAll();
        QTest::keyClicks(f->name(), "Best");
        UPDRAFT_COMPARE(f->product()->text(), QString("better-notes2"));
        f->version()->setText("two");
        REQUIRE(!b.view->makeButton()->isEnabled());
        REQUIRE_MESSAGE(b.view->hint()->text().startsWith("Version: "), qPrintable(b.view->hint()->text()));
    }

    void anInstallerNobodyKnowsNeedsAPerson()
    {
        Bench b;
        b.open(b.put("install-thing.exe", ProgramSamples::windows(0x14c, 2, {"Thing", "3.0", ""})));
        const auto *f = b.view->form();
        REQUIRE((f->attended()->isVisible() && f->attended()->isChecked() && f->arguments()->isVisible() && f->way()->isVisible() && !f->folder()->isVisible()));
        REQUIRE(b.view->notes()->text().contains("external_installers"));
        b.snap("packager-old-3-installer");
        f->way()->setCurrentIndex(1);   // or it is only a program after all
        REQUIRE((!f->attended()->isVisible() && f->folder()->isVisible()));
        REQUIRE(!b.view->notes()->text().contains("external_installers"));
        f->way()->setCurrentIndex(0);
        f->system()->setCurrentIndex(f->system()->findData("windows9x-x86"));   // its client always shows installers
        REQUIRE(!f->attended()->isVisible());
    }

    void aPackageIsMadeAndReplacedOnlyWhenAsked()
    {
        Bench b;
        b.open(b.put("tidy up 1.2.sh", kScript));
        auto *f = b.view->form();
        f->system()->setCurrentIndex(f->system()->findData(QString::fromStdString(base::Platform::currentPlatformId())));
        f->arguments()->setText("--deep \"two words\"");
        REQUIRE((f->recipe().arguments == std::vector<std::string>{"--deep", "two words"}));
        b.make();
        const QString file = b.dir.filePath("out/tidy-up-1.2.0-" + QString::fromStdString(base::Platform::currentPlatformId()) + ".upkg");
        REQUIRE_MESSAGE(QFileInfo::exists(file), qPrintable(b.view->message()->text()));
        REQUIRE(b.view->message()->text().endsWith("is ready."));
        b.snap("packager-old-4-made");

        int asked = 0;
        bool answer = false;
        b.view->setConfirm([&](const QString &name) { ++asked; REQUIRE(file.endsWith(name)); return answer; });
        REQUIRE(writeFile(file, "mine"));
        b.make();
        UPDRAFT_COMPARE(readAll(file), QByteArray("mine"));
        answer = true;
        b.make();
        UPDRAFT_COMPARE(asked, 2);
        REQUIRE(readAll(file) != QByteArray("mine"));
    }

    // The next version of the same thing starts with what was put right last time, says so, and lets go of it again.
    void correctionsAreRememberedForTheSameThing()
    {
        Bench b;
        QSettings settings(b.dir.filePath("s.ini"), QSettings::IniFormat);
        b.view->setSettings(&settings);
        const auto thing = [&](const char *version, const char *company = "Thing Ltd") {
            b.open(b.put("install-thing.exe", ProgramSamples::windows(0x14c, 2, {"Thing", version, company})));
        };
        auto *f = b.view->form();
        thing("3.0");
        REQUIRE(!f->fromLastTime()->isVisible());
        const QString suggested = f->product()->text();
        f->product()->setText("acme-thing");
        f->arguments()->setText("--quiet");
        f->attended()->setChecked(false);
        b.view->startOver();   // nothing was made of it: nothing is kept
        thing("3.0");
        UPDRAFT_COMPARE(f->product()->text(), suggested);
        f->product()->setText("acme-thing");
        f->arguments()->setText("--quiet");
        f->attended()->setChecked(false);
        b.make();
        REQUIRE_MESSAGE(b.view->message()->text().endsWith("is ready."), qPrintable(b.view->message()->text()));

        thing("4.0");
        UPDRAFT_COMPARE(f->product()->text() + '|' + f->arguments()->text(), QString("acme-thing|--quiet"));
        REQUIRE((!f->attended()->isChecked() && f->version()->text().startsWith("4.0")));
        REQUIRE(f->fromLastTime()->isVisible());
        UPDRAFT_COMPARE(f->fromLastTime()->text(), QString("As last time: ID, arguments, who clicks."));
        b.snap("packager-old-10-as-last-time");
        thing("4.0", "Somebody Else");   // the same name from others is another thing
        UPDRAFT_COMPARE(f->product()->text(), suggested);
        thing("4.0");
        f->suggestionButton()->click();
        REQUIRE((f->product()->text() == suggested && f->attended()->isChecked() && f->arguments()->text().isEmpty() && !f->fromLastTime()->isVisible()));
        b.make();
        thing("5.0");
        REQUIRE((f->product()->text() == suggested && !f->fromLastTime()->isVisible()));
    }

    void aReleaseIsSignedWithAKeyThatIsNotKept()
    {
        Bench b;
        const QString ini = b.dir.filePath("s.ini");
        QSettings settings(ini, QSettings::IniFormat);
        b.view->setSettings(&settings);
        b.open(b.put("tidy 1.0.sh", kScript));
        auto *o = b.view->output();
        o->releaseBox()->setChecked(true);
        REQUIRE((!b.view->makeButton()->isEnabled() && !o->folderEdit()->isVisible() && o->keyEdit()->isVisible()));
        o->updatesEdit()->setPath(b.dir.filePath("updates"));
        o->keyEdit()->setPath(b.put("bad.key", "nonsense"));
        o->notesEdit()->setPlainText("Tidier.");
        b.view->makeButton()->click();   // the key is read first: nothing is started
        REQUIRE(!b.view->busy());
        REQUIRE(!QFileInfo::exists(b.dir.filePath("updates/tidy")));
        const ui_style::Tone tone = ui_style::Callout::toneOf(b.view->message()->parentWidget());
        REQUIRE((tone == ui_style::Tone::Danger && !b.view->message()->text().isEmpty()));

        const std::string secret = base::Crypto::toBase64(base::Crypto::generateKeyPair().secretKey);
        o->keyEdit()->setPath(b.put("release.key", secret));
        b.make();
        REQUIRE_MESSAGE(b.view->message()->text().contains("is signed"), qPrintable(b.view->message()->text()));
        b.snap("packager-old-5-release");
        settings.sync();
        const QByteArray kept = readAll(ini);
        REQUIRE((kept.contains("release.key") && !kept.contains(QByteArray::fromStdString(secret))));

        Bench again;
        again.view->setSettings(&settings);
        REQUIRE((again.view->output()->release() && again.view->output()->key().path() == b.dir.filePath("release.key").toStdString()));
    }

    // As a release on GitHub (a stand-in): the token is asked for once and kept in the secret store, never in the settings.
    void aReleaseGoesToGitHub()
    {
        test::FakeGitHub gh;
        REQUIRE(gh.start());
        gh.requiredToken = "ghp_madeUp";
        std::string api = gh.baseUrl().toString();
        while (api.ends_with('/')) api.pop_back();
        Bench b;
        const QString ini = b.dir.filePath("s.ini");
        QSettings settings(ini, QSettings::IniFormat);
        b.view->setSettings(&settings);
        b.view->setGitHub(api);
        b.view->offerRollouts();
        b.open(b.put("tidy 1.0.sh", kScript));
        auto *o = b.view->output();
        o->releaseBox()->setChecked(true);
        o->whereBox()->setCurrentIndex(1);
        REQUIRE((o->repoEdit()->isVisible() && o->tokenEdit()->isVisible() && !o->updatesEdit()->isVisible()));
        o->keyEdit()->setPath(b.put("release.key", base::Crypto::toBase64(base::Crypto::generateKeyPair().secretKey)));
        o->repoEdit()->setText("acme");
        REQUIRE(b.view->hint()->text().contains("owner/repo"));
        o->repoEdit()->setText("acme/tidy");
        REQUIRE(b.view->hint()->text().contains("token"));
        o->tokenEdit()->setText("ghp_madeUp");
        b.snap("packager-old-8-github");
        b.make();
        REQUIRE_MESSAGE(b.view->message()->text().endsWith("is signed and on GitHub."), qPrintable(b.view->message()->text()));
        REQUIRE((o->token().isEmpty() && o->tokenEdit()->placeholderText() == "Saved on this computer"));
        const auto names = gh.assetNames("acme", "tidy", "v1.0.0");
        UPDRAFT_COMPARE(names.size(), std::size_t(3));
        REQUIRE((names[0].starts_with("tidy-1.0.0-") && names[1] == "manifest.json" && names[2] == "manifest.json.sig"));   // the manifest after its files
        settings.sync();
        REQUIRE((readAll(ini).contains("acme/tidy") && !readAll(ini).contains("ghp_madeUp")));
        UPDRAFT_COMPARE(keys::KeyRing::shared().githubToken(api), std::string("ghp_madeUp"));

        QSignalSpy wanted(b.view, &PackagerView::rolloutRequested);
        REQUIRE(b.view->rolloutButton()->isVisible());
        b.snap("packager-old-9-on-github");
        b.view->rolloutButton()->click();
        UPDRAFT_COMPARE(wanted.size(), 1);
        UPDRAFT_COMPARE(wanted[0][0].toString() + '|' + wanted[0][1].toString(), QString("tidy|1.0.0"));
        b.make();   // that version is there already
        REQUIRE((ui_style::Callout::toneOf(b.view->message()->parentWidget()) == ui_style::Tone::Danger && !b.view->rolloutButton()->isVisible()));
    }

    void whatCannotBePackagedSaysWhy()
    {
        Bench b;
        b.open(b.put("nothing.txt", ""));
        REQUIRE_MESSAGE((b.view->message()->text().startsWith("nothing.txt can't be packaged: ") && b.view->message()->text().contains("empty")), qPrintable(b.view->message()->text()));
        REQUIRE((b.view->dropArea()->isVisible() && !b.view->makeButton()->isVisible()));
        b.snap("packager-old-6-refused");
        b.open(b.put("tidy 1.0.sh", kScript));   // and the next one starts afresh
        REQUIRE((!b.view->message()->isVisible() && b.view->form()->isVisible()));
        b.view->startOver();
        REQUIRE((b.view->dropArea()->isVisible() && b.view->hint()->text().isEmpty()));
    }

    void aFolderIsDropped()
    {
        Bench b;
        b.put("Kit 1.0/install.sh", kScript);
        b.put("Kit 1.0/data.txt", "x");
        QMimeData web, two, one;
        web.setUrls({QUrl("https://example.org/a.zip")});
        two.setUrls({QUrl::fromLocalFile(b.dir.path()), QUrl::fromLocalFile(b.dir.path())});
        one.setUrls({QUrl::fromLocalFile(b.dir.filePath("Kit 1.0"))});
        for (const auto &[data, taken] : {std::pair(&web, false), std::pair(&two, false), std::pair(&one, true)}) {
            QDragEnterEvent enter(QPoint(5, 5), Qt::CopyAction, data, Qt::LeftButton, Qt::NoModifier);
            enter.setAccepted(false);
            QApplication::sendEvent(b.view, &enter);
            UPDRAFT_COMPARE(enter.isAccepted(), taken);
        }
        QSignalSpy looked(b.view, &PackagerView::looked);
        QDropEvent drop(QPointF(5, 5), Qt::CopyAction, &one, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(b.view, &drop);
        REQUIRE(looked.wait(20000));
        const auto *f = b.view->form();
        REQUIRE((f->start()->isVisible() && f->start()->currentText() == "install.sh" && f->arguments()->isVisible()));
        f->start()->setCurrentIndex(0);
        REQUIRE((f->recipe().start.empty() && !f->arguments()->isVisible()));
        b.snap("packager-old-7-folder");
    }

    void workStopsWhenAsked()
    {
        int done = 0;
        std::atomic<bool> stopped{false};
        const auto untilCancelled = [&](BackgroundJob *j) {
            return [&, j] {
                QElapsedTimer t;
                t.start();
                while (!j->cancelled() && t.elapsed() < 20000) std::this_thread::sleep_for(std::chrono::milliseconds(2));
                stopped = j->cancelled();
                return std::function<void()>([&] { ++done; });
            };
        };
        {
            BackgroundJob job;
            QSignalSpy finished(&job, &BackgroundJob::finished);
            REQUIRE(job.start(untilCancelled(&job)));
            REQUIRE(!job.start([] { return std::function<void()>(); }));   // one at a time
            job.cancel();
            REQUIRE(finished.wait(20000));
            REQUIRE((stopped && !job.running()));
            stopped = false;
            REQUIRE(job.start(untilCancelled(&job)));
        }   // the window closes meanwhile
        REQUIRE(stopped);
        QCoreApplication::processEvents();
        UPDRAFT_COMPARE(done, 0);
        BackgroundJob upload;   // past the point of no return: it is finished, and said
        QSignalSpy committed(&upload, &BackgroundJob::committed), finished(&upload, &BackgroundJob::finished);
        std::atomic<bool> go{false};
        REQUIRE(upload.start([&] { REQUIRE(upload.commit()); while (!go) std::this_thread::sleep_for(std::chrono::milliseconds(2)); return std::function<void()>([&] { ++done; }); }));
        REQUIRE(committed.wait(20000));
        upload.cancel();
        go = true;
        REQUIRE(finished.wait(20000));
        UPDRAFT_COMPARE(done, 1);
    }

    void everyControlHasAName()
    {
        Bench b;
        b.open(b.put("install-thing.exe", ProgramSamples::windows(0x14c, 2, {"Thing", "3.0", ""})));
        for (auto *w : b.view->findChildren<QWidget *>()) {
            const bool control = qobject_cast<QLineEdit *>(w) || qobject_cast<QComboBox *>(w) || qobject_cast<QPlainTextEdit *>(w);
            const auto *button = qobject_cast<QAbstractButton *>(w);
            if (!control && !button) continue;
            const QString name = w->accessibleName().isEmpty() && button ? button->text() : w->accessibleName();
            REQUIRE_MESSAGE(!name.trimmed().isEmpty(), w->metaObject()->className());
        }
    }
};

UPDRAFT_CASE(TstPackagerView, aFileFillsItselfIn)
UPDRAFT_CASE(TstPackagerView, anInstallerNobodyKnowsNeedsAPerson)
UPDRAFT_CASE(TstPackagerView, aPackageIsMadeAndReplacedOnlyWhenAsked)
UPDRAFT_CASE(TstPackagerView, correctionsAreRememberedForTheSameThing)
UPDRAFT_CASE(TstPackagerView, aReleaseIsSignedWithAKeyThatIsNotKept)
UPDRAFT_CASE(TstPackagerView, aReleaseGoesToGitHub)
UPDRAFT_CASE(TstPackagerView, whatCannotBePackagedSaysWhy)
UPDRAFT_CASE(TstPackagerView, aFolderIsDropped)
UPDRAFT_CASE(TstPackagerView, workStopsWhenAsked)
UPDRAFT_CASE(TstPackagerView, everyControlHasAName)
