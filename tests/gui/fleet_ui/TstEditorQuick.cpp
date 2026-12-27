// The script editor and the question before a run in the Qt Quick console: text that comes back byte for byte, files
// and recovery, who a run reaches, the rules for asking, and whole runs through a real fleet server and a real agent.
// UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "../../agent/AgentFixture.h"
#include "../../agent/Fixture.h"
#include "../../agent/TestEngine.h"
#include "../support/GuiTestNetwork.h"
#include "Probe.h"
#include "Refresher.h"
#include "ScriptWorld.h"
#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/fleet_ui/ScriptOrigin.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/quick_style/Engine.h"

#include <QClipboard>
#include <QElapsedTimer>
#include <QGuiApplication>

using namespace updraft;
using namespace updraft::fleet_ui;
using code_edit::ScriptText;
using test::QuickLook;
using test::ScriptWorld;
using Eol = ScriptText::Eol;

namespace
{

const Probe kProbes[] =
{
    {
        "sh",
        "{ shasum -a 256 \"$0\" 2>/dev/null || sha256sum \"$0\"; } | cut -c1-64\n"
    },
    {
        "bash",
        "{ shasum -a 256 \"$0\" 2>/dev/null || sha256sum \"$0\"; } | cut -c1-64\n"
    },
    {
        "zsh",
        "{ shasum -a 256 \"$0\" 2>/dev/null || sha256sum \"$0\"; } | cut -c1-64\n"
    },
    {
        "powershell",
        "(Get-FileHash -Algorithm SHA256 $PSCommandPath).Hash.ToLower()\n"
    },
    {
        "pwsh",
        "(Get-FileHash -Algorithm SHA256 $PSCommandPath).Hash.ToLower()\n"
    },
    {
        "python3",
        "import hashlib\nprint(hashlib.sha256(open(__file__, 'rb').read()).hexdigest())\n"
    },
    {
        "perl",
        "use Digest::SHA;\nprint Digest::SHA->new(256)->addfile($0, 'b')->hexdigest, \"\\n\";\n"
    },
    {
        "ruby",
        "require 'digest'\nputs Digest::SHA256.file(__FILE__).hexdigest\n"
    },
    {
        "node",
        "console.log(require('crypto').createHash('sha256').update(require('fs').readFileSync(__filename)).digest('hex'))\n"
    },
};

const QByteArray kClean =
    "#!/bin/bash\n# Free some space on the build machines\nset -euo pipefail\n\nCACHE=\"$HOME/Library/Caches\"\nfor dir in \"$CACHE\"/*; do\n"
    "  if [ -d \"$dir\" ]; then\n    size=$(du -sk \"$dir\" | cut -f1)\n    echo \"$dir: ${size} KiB\"\n  fi\ndone\nexit 0\n";

ScriptEditorDesk* editor(const ScriptWorld& w)
{
    return w.made->editor()->desk();
}

QQuickWindow* window(const ScriptWorld& w)
{
    return w.made->editor()->window();
}

// Opens it as the console does.
ScriptEditorDesk* opened(const ScriptWorld& w, const QStringList& machines = {})
{
    w.core.scriptDesk()->open(machines);
    UPDRAFT_TRY(window(w)->isActive(), 5000);
    return editor(w);
}

void typed(const ScriptWorld& w, const QString& text)
{
    editor(w)->source()->document()->cursor().insertText(text);
}

// A sheet of the window, or of the tab in front.
bool open(const QQuickWindow* w, const char* sheet)
{
    const QObject *view = w->property("view").value<QObject*>(), *s = w->findChild<QObject*>(sheet);
    if (!s && view)
    {
        s = view->findChild<QObject*>(sheet);
    }

    return s && s->property("opened").toBool();
}

}

class TstEditorQuick
{
public:
    void filesKeepTheirBytesAndLanguage()
    {
        ScriptWorld world;
        ScriptEditorDesk* desk = opened(world);
        ScriptSource* source = desk->source();
        UPDRAFT_COMPARE(source->interpreter(), QString("bash"));

        for (const QByteArray& b :
             {
                 QByteArray(""), QByteArray("x"), QByteArray("a\nb\n"), QByteArray("a\r\nb\r\n"), QByteArray("a\r\nb"),
                 QByteArray("\n\n"), QByteArray("tab\there  \n"), QByteArray("nbsp\xC2\xA0 and \xE2\x80\xA8 sep"),
                 QByteArray("caf\xC3\xA9 \xF0\x9F\x98\x80"), QByteArray("\xE2\x80\xAE rtl \xE2\x80\x8B"),
                 QByteArray("\x01\x1b[0m\x7f")
             })
        {
            UPDRAFT_COMPARE(source->openText("sh", b, {}), QString());
            REQUIRE_MESSAGE(source->body() == b,
                            (b.toHex() + " " + source->body().toHex()).toStdString()); // through the real text area
        }

        const auto in = [&](const char* name)
        {
            return world.dir.filePath(name);
        };

        const QByteArray bytes = "\xEF\xBB\xBFWrite-Output 1\r\nWrite-Output \xC2\xA0 2";
        REQUIRE(updraft::test::writeFile(in("a.ps1"), bytes));
        UPDRAFT_COMPARE(source->openFile(in("a.ps1"), source->interpreter()), QString());
        UPDRAFT_COMPARE(source->interpreter(), QString("powershell"));
        REQUIRE(source->eol() == Eol::Crlf);
        REQUIRE(source->origin().contains("byte order mark"));
        REQUIRE(!source->modified());
        UPDRAFT_COMPARE(source->body(), bytes.mid(3)); // what is signed
        REQUIRE(source->saveTo(in("b.ps1")));
        UPDRAFT_COMPARE(updraft::test::readAll(in("b.ps1")), bytes); // what is saved
        REQUIRE(updraft::test::writeFile(in("c.sh"), "#!/usr/bin/perl\nprint 1;\n"));
        UPDRAFT_COMPARE(source->openFile(in("c.sh"), source->interpreter()), QString());
        UPDRAFT_COMPARE(source->interpreter(), QString("perl")); // the first line wins
        source->setInterpreter("ruby");                          // and a person over both
        UPDRAFT_COMPARE(source->interpreter(), QString("ruby"));
        UPDRAFT_COMPARE(source->languages()[source->language()], QString("Ruby"));
        REQUIRE(updraft::test::writeFile(in("mixed.sh"), "a\r\nb\nc\n"));
        source->openFile(in("mixed.sh"), source->interpreter());
        REQUIRE(source->modified()); // it is no longer the file's text, and says so
        REQUIRE(source->origin().contains("different ways"));
        REQUIRE(updraft::test::writeFile(in("bad.sh"), QByteArray("\xFF\xFE"
                                                                  "a\0",
                                                                  4)));
        REQUIRE(source->openFile(in("bad.sh"), source->interpreter()).contains("UTF-16"));
        REQUIRE(!source->openFile(in("none.sh"), source->interpreter()).isEmpty());
        UPDRAFT_COMPARE(source->drafts().recent(),
                        (QStringList{ in("mixed.sh"), in("c.sh"), in("b.ps1"), in("a.ps1") }));
        UPDRAFT_COMPARE(int(world.made->editor()->tabs()->recent().size()), 4);
        source->newScript("cmd", "@echo off\r\n");
        REQUIRE(source->eol() == Eol::Crlf);
        UPDRAFT_COMPARE(source->body(), QByteArray("@echo off\r\n"));
        source->setLineEnd(0);
        UPDRAFT_COMPARE(source->body(), QByteArray("@echo off\n"));
        REQUIRE(source->modified());
        source->newScript("cmd");
        REQUIRE(source->eol() == Eol::Crlf); // a new batch file gets CRLF
        source->newScript("sh");
        REQUIRE(source->eol() == Eol::Lf);
    }

    void unsavedTextIsAskedAboutAndSurvivesACrash()
    {
        QTemporaryDir kept;
        QString store;
        const auto drafts = [&store]
        {
            return QDir(store).entryList({ "*.draft" });
        };

        {
            ScriptWorld world;
            store = world.dir.filePath("drafts");
            ScriptEditorDesk* desk = opened(world);
            ScriptSource* source = desk->source();
            QQuickWindow* in = window(world);
            source->newScript("python3");
            typed(world, QString::fromUtf8("token = 'abc'\xC2\xA0\n\xC2\xA0"));
            UPDRAFT_TRY_COMPARE(drafts().size(), qsizetype(1), 10000);
            const QString draft = store + "/" + drafts().first();
#ifndef Q_OS_WIN
            UPDRAFT_COMPARE(int(QFile::permissions(draft) & 0x0077), 0); // the owner's alone
#endif
            world.made->editor()->tabs()->close(0); // the only tab, so the window
            UPDRAFT_TRY(open(in, "unsavedSheet"), 5000);
            world.look(in, "editor-4-unsaved");
            REQUIRE(QuickLook::click(in, "no"));
            REQUIRE(source->body().startsWith("token"));
            in->close(); // Cancel keeps it open
            UPDRAFT_TRY(open(in, "unsavedSheet"), 5000);
            REQUIRE(in->isVisible());
            REQUIRE(QuickLook::click(in, "no"));
            REQUIRE(in->isVisible());

            {
                // another console leaves a draft alone whose editor is open
                ScriptDrafts other(store);
                REQUIRE(!other.recover().has_value());
            }

            // Save asks for a name; none given, and it stays as it is
            const auto ask = [](const QString&)
            {
                return QString();
            };

            source->setAskSave(ask);
            in->close();
            UPDRAFT_TRY(open(in, "unsavedSheet"), 5000);
            REQUIRE(QuickLook::click(in, "yes"));
            REQUIRE((in->isVisible() && source->modified()));
            // another script from the console gets a tab of its own
            world.core.scriptDesk()->openText({ "sh", "echo other\n", "From elsewhere.", {} });
            UPDRAFT_COMPARE(world.made->editor()->tabs()->rowCount(), 2);
            REQUIRE((editor(world)->source()->body() == "echo other\n" && source->body().startsWith("token")));
            // the crash: the draft is left behind by an editor that is gone
            REQUIRE(QFile::copy(draft, kept.filePath("kept")));
            in->close();
            UPDRAFT_TRY(open(in, "unsavedSheet"), 5000);
            REQUIRE(QuickLook::click(in, "link"));
            UPDRAFT_TRY(!in->isVisible(), 5000);
            UPDRAFT_COMPARE(drafts().size(), qsizetype(0)); // thrown away on purpose: gone
            REQUIRE(!world.desk()->inEditor());
        }

        ScriptWorld world;
        store = world.dir.filePath("drafts");
        REQUIRE(QDir().mkpath(store));
        REQUIRE(QFile::copy(kept.filePath("kept"), store + "/dead.draft"));
        REQUIRE(QFile::copy(kept.filePath("kept"), store + "/dead2.draft"));
        ScriptSource* source = opened(world)->source();
        UPDRAFT_COMPARE(world.made->editor()->tabs()->rowCount(), 2); // each has its tab, and there is no empty one
        world.made->editor()->tabs()->close(1);
        world.made->editor()->desk()->source()->answer(ScriptSource::Discard);
        UPDRAFT_COMPARE(world.made->editor()->tabs()->rowCount(), 1);
        UPDRAFT_COMPARE(source->interpreter(), QString("python3"));
        REQUIRE(source->body().startsWith("token = 'abc'"));
        REQUIRE(source->body().endsWith("\xC2\xA0"));
        REQUIRE(source->modified());
        REQUIRE(source->origin().contains("Recovered"));
        REQUIRE(source->saveTo(world.dir.filePath("saved.py")));
        UPDRAFT_COMPARE(drafts().size(), qsizetype(0)); // saved: no copy stays behind
        window(world)->close();
        REQUIRE(!window(world)->isVisible());
        opened(world); // the same script is still there
        REQUIRE(source->body().startsWith("token"));
    }

    void warningsTheSizeAndTheLimitsAreShown()
    {
        ScriptWorld world;
        ScriptEditorDesk* desk = opened(world, { ScriptWorld::kMac, ScriptWorld::kPc });
        ScriptSource* source = desk->source();
        source->openText("zsh", "#!/bin/bash\r\npassword=hunter22\r\n", {});
        const auto has = [desk](const QString& text)
        {
            for (const QVariantMap& r : desk->warnings()->rows())
            {
                if (r["text"].toString().contains(text))
                {
                    return true;
                }
            }

            return false;
        };

        UPDRAFT_TRY(has("names bash"), 5000);
        REQUIRE(has("password or token"));
        REQUIRE(has("Windows can't run Zsh"));
        REQUIRE(has("CRLF"));
        UPDRAFT_COMPARE(desk->tabs().first(), QString("Warnings (4)"));
        UPDRAFT_COMPARE(desk->whyNotRun(), QString()); // advice only
        QString second;

        for (const QVariantMap& r : desk->warnings()->rows())
        {
            if (r["line"].toInt() == 2)
            {
                second = "warning" + r["key"].toString();
            }
        }

        UPDRAFT_TRY(QuickLook::item(window(world), second), 5000);
        REQUIRE(QuickLook::click(window(world), second));
        UPDRAFT_COMPARE(source->document()->line(), 2);
        const auto full = [&](const QByteArray& body)
        {
            source->openText("sh", body, {});
            UPDRAFT_TRY(desk->size().startsWith(QString::number(double(body.size()) / 1024, 'f', 1)), 5000);
            QTest::qWait(250);
            return desk->fullness();
        };

        UPDRAFT_COMPARE(full(QByteArray(48 * 1024, 'x')), 100);
        UPDRAFT_COMPARE(desk->whyNotRun(), QString());
        REQUIRE(full(QByteArray(48 * 1024 + 1, 'x')) > 100);
        REQUIRE(desk->whyNotRun().contains("Too large"));
        REQUIRE(!QuickLook::enabled(window(world), "run"));
        REQUIRE(full(QByteArray(40 * 1024, '"')) > 100); // fits as text, not once written as JSON
        REQUIRE(desk->size().startsWith("40.0 of 48 KiB"));
        REQUIRE(!QuickLook::enabled(window(world), "run"));
        REQUIRE(full("echo\n") < 5);

        // the limits: each problem at its field, and nothing goes out with one
        desk->setArguments("--role \"two words");
        REQUIRE(!desk->argumentsProblem().isEmpty());
        UPDRAFT_COMPARE(desk->whyNotRun(), desk->argumentsProblem());
        desk->setArguments("--role \"two words\"");
        world.type(window(world), "editorLimit", "0");
        REQUIRE(!desk->limitProblem().isEmpty());
        REQUIRE(!QuickLook::enabled(window(world), "run"));
        world.type(window(world), "editorLimit", "10");
        desk->checks()->add();
        const QString first = desk->checks()->rows()->rows()[0]["key"].toString();
        desk->checks()->setValue(first, "zero");
        UPDRAFT_COMPARE(desk->checks()->rows()->rows()[0]["problem"].toString(),
                        QString("An exit code is a whole number."));
        world.look(window(world), "editor-2-problems");
        desk->checks()->setValue(first, "0");
        desk->checks()->add();
        const QString other = desk->checks()->rows()->rows()[1]["key"].toString();
        desk->checks()->setKind(other, 3);
        desk->checks()->setValue(other, "bin/test");
        REQUIRE(desk->whyNotRun().contains("whole path"));
        desk->checks()->setValue(other, "/bin/test -d \"/a b\"");
        desk->checks()->setName(other, "check-1");
        REQUIRE(desk->whyNotRun().contains("has this name"));
        desk->checks()->setName(other, "up");
        UPDRAFT_COMPARE(desk->whyNotRun(), QString());
        QString why;
        const auto answer = desk->request(&why);
        REQUIRE(answer);
        UPDRAFT_COMPARE(answer->script.args, (std::vector<std::string>{ "--role", "two words" }));
        UPDRAFT_COMPARE(answer->script.timeoutSec, 600);
        UPDRAFT_COMPARE(answer->validMinutes, 60);
        UPDRAFT_COMPARE(answer->script.checks[1].args, (std::vector<std::string>{ "-d", "/a b" }));
        desk->setLimits(answer->script); // there and back
        UPDRAFT_COMPARE(desk->request(&why)->script.args, answer->script.args);
        UPDRAFT_COMPARE(desk->request(&why)->script.checks[1].args, answer->script.checks[1].args);

        source->openText("sh", "if true; then\n", {});
        desk->checkSyntax();
        UPDRAFT_TRY(desk->said() != QString::fromUtf8("Checking…"), 20000);
        source->openText("perl", "BEGIN { die }", {});
        desk->checkSyntax();
        UPDRAFT_TRY(desk->said().startsWith("Not checked."), 20000);

        QByteArray body; // the largest script stays quick to edit

        while (body.size() < 47 * 1024)
        {
            body += "if [ \"$x\" = 'y' ]; then echo ${x} | grep -v \"a b\"; fi # note\n";
        }

        QElapsedTimer timer;
        timer.start();
        source->openText("bash", body, {});

        for (int i = 0; i < 20; ++i)
        {
            typed(world, "x");
        }

        source->openText("perl", QByteArray(47 * 1024, '/'), {});
        typed(world, "s{(");
        QuickLook::settle();
        REQUIRE_MESSAGE(timer.elapsed() < 15000, timer.elapsed());
    }

    void whoItIsForIsChosenByAPerson()
    {
        ScriptWorld world;
        ScriptEditorDesk* desk = opened(world);
        QQuickWindow* in = window(world);
        world.look(in, "editor-0-empty");
        desk->source()->openText(
            "bash", kClean,
            "From the Scripts page (cmd-1a2b). Approved by this console: this is the text it approved.");
        REQUIRE(desk->target()->target().isEmpty()); // nobody to start with
        UPDRAFT_COMPARE(desk->whyNotRun(), QString("Choose who it is for."));
        REQUIRE(!QuickLook::enabled(in, "run"));
        world.desk()->machines()->list()->choose(ScriptWorld::kMac);
        desk->look();
        UPDRAFT_COMPARE(desk->selection(), 1);
        REQUIRE(QuickLook::click(in, "useSelection"));
        UPDRAFT_COMPARE(desk->target()->target().machines, std::vector<std::string>{ ScriptWorld::kMac });
        UPDRAFT_COMPARE(desk->reach(), QString("1 machine will run it"));
        world.client.refresh(); // a poll keeps the choice
        test::Wait::wait(300);
        UPDRAFT_COMPARE(desk->target()->target().machines, std::vector<std::string>{ ScriptWorld::kMac });
        UPDRAFT_COMPARE(desk->whyNotRun(), QString());
        desk->source()->document()->goToLine(7);
        world.look(in, "editor-1-script");
        QObject* finder = QuickLook::item(in, "script");
        REQUIRE(finder);
        in->setProperty("menus", true); // as it is where there is no menu bar
        QuickLook::settle();
        REQUIRE(QuickLook::click(in, "editMenu"));
        UPDRAFT_TRY(QuickLook::item(in, "menuFind"), 5000);
        REQUIRE(QuickLook::click(in, "menuFind"));
        UPDRAFT_TRY(QuickLook::item(in, "findWhat"), 5000);
        world.type(in, "findWhat", "dir");
        UPDRAFT_COMPARE(QuickLook::text(in, "findSaid"), QString("4 found"));
        REQUIRE(QuickLook::click(in, "editMenu"));
        UPDRAFT_TRY(QuickLook::item(in, "menuReplace"), 5000);
        REQUIRE(QuickLook::click(in, "menuReplace"));
        UPDRAFT_TRY(QuickLook::item(in, "replaceAll"), 5000);
        world.look(in, "editor-3-find");
        QTest::keyClick(in, Qt::Key_Escape);
        REQUIRE(!QuickLook::item(in, "findWhat"));
        REQUIRE(QuickLook::item(in, "script")->hasActiveFocus());
        QTest::keyClick(in, Qt::Key_F6); // out of the text, where Tab indents
        REQUIRE(!QuickLook::item(in, "script")->hasActiveFocus());
        REQUIRE(QuickLook::click(in, "fileMenu"));
        world.look(in, "editor-5-menu");
        QTest::keyClick(in, Qt::Key_Escape);

        // who can't be sent a script is said here, and what to do about it is asked before it is signed
        REQUIRE(!QuickLook::item(in, "missed"));
        test::Wait::wait(300); // the list it asked for when it opened
        world.core.privateScripts()->setMachines({});
        UPDRAFT_TRY(QuickLook::item(in, "missed"), 5000);
        REQUIRE(desk->missed().contains("Not in the fleet"));
        REQUIRE(!QuickLook::item(in, "leaveOut"));
    }

    void theKeysWorkWithTheMenusInTheWindow()
    {
        ScriptWorld world;
        EditorTabs docs(&world.core, world.dir.filePath("keys"));
        const auto in = quick_style::Engine::shared().window("Updraft.Fleet", "EditorMain",
                                                             {
                                                                 { "docs", QVariant::fromValue(&docs) },
                                                                 { "fleet", QVariant::fromValue(world.desk()) },
                                                                 { "menus", true }
                                                             }); // as on Windows and Linux
        in->show();
        in->requestActivate();
        UPDRAFT_TRY(in->isActive(), 5000);
        docs.desk()->source()->openText("sh", "echo dir dir\n", {});
        // with the text a keyboard sends along: none, or a control character on Linux
        const auto press = [&in](Qt::Key key, Qt::KeyboardModifiers with, const QString& text = {})
        {
            QTest::sendKeyEvent(QTest::Click, in.get(), key, text, with);
        };

        const auto shown = [&in](const char* name)
        {
            return QuickLook::item(in.get(), name) != nullptr;
        };

        press(Qt::Key_F, Qt::ControlModifier); // before any menu was opened
        UPDRAFT_TRY(shown("findWhat"), 5000);
        world.type(in.get(), "findWhat", "dir");

        for (const char* from : { "findWhat", "script" })
        {
            for (const QString& text : { QString(), QString(QChar(6)) })
            {
                REQUIRE(!shown("replaceAll"));
                QuickLook::item(in.get(), from)->forceActiveFocus();
                press(Qt::Key_F, Qt::ControlModifier | Qt::AltModifier, text);
                UPDRAFT_TRY(shown("replaceAll"), 5000);
                REQUIRE(QuickLook::item(in.get(), "findWhat")->hasActiveFocus());
                UPDRAFT_COMPARE(QuickLook::text(in.get(), "findWhat"), QString("dir"));
                press(Qt::Key_F, Qt::ControlModifier); // back to Find alone
                UPDRAFT_TRY(!shown("replaceAll"), 5000);
            }
        }

        for (const char* menu : { "editMenu", "fileMenu" })
        {
            // and once they were
            REQUIRE(QuickLook::click(in.get(), menu));
            test::Wait::wait(100);
            press(Qt::Key_Escape, {});
            test::Wait::wait(100);
        }

        press(Qt::Key_F, Qt::ControlModifier | Qt::AltModifier);
        UPDRAFT_TRY(shown("replaceAll"), 5000);
        int asked = 0;
        const auto ask = [&asked](const QString&)
        {
            ++asked;
            return QString();
        };

        docs.desk()->source()->setAskSave(ask);
        press(Qt::Key_S, Qt::ControlModifier);
        UPDRAFT_COMPARE(asked, 1);
        press(Qt::Key_S, Qt::ControlModifier | Qt::ShiftModifier);
        UPDRAFT_COMPARE(asked, 2);
        press(Qt::Key_N, Qt::ControlModifier);
        UPDRAFT_COMPARE(docs.rowCount(), 2);
        UPDRAFT_COMPARE(docs.desk()->source()->body(), QByteArray());
        press(Qt::Key_W, Qt::ControlModifier);
        UPDRAFT_COMPARE(docs.rowCount(), 1);
        REQUIRE(in->isVisible());
    }

    void theConfirmationRules()
    {
        ScriptWorld world;
        RunReview* review = world.desk()->review();
        ScriptRunRequest one;
        one.script.interpreter = "pwsh";
        one.script.body = "Write-Output 1\n";
        one.script.args = { "a b" };
        one.name = "<b>fix</b>.ps1";
        one.target.machines = { ScriptWorld::kMac };
        std::optional<ScriptDesk::Confirmation> got;
        const auto ask = [&](const ScriptRunRequest& q, const QJsonArray& machines)
        {
            got.reset();
            const auto peer = [&got](const ScriptDesk::Confirmation& c)
            {
                got = c;
            };

            review->ask(
            {
                q, ScriptReach::of(machines, q.target, QString::fromStdString(q.script.interpreter)),
                fleet::ScriptLint::check(q.script.interpreter, "password=hunter22"), true
            },
                        peer);
        };

        const auto fact = [review](const char* name)
        {
            for (const QVariant& f : review->facts())
            {
                if (f.toMap()["name"] == QLatin1String(name))
                {
                    return f.toMap()["value"].toString();
                }
            }

            return QString("(none)");
        };

        ask(one, world.client.machines());
        UPDRAFT_TRY(open(world.w(), "runSheet"), 5000);
        UPDRAFT_COMPARE(review->whyNot(), QString());
        REQUIRE(!review->counts());
        UPDRAFT_COMPARE(fact("Script"), QString("<b>fix</b>.ps1"));
        UPDRAFT_COMPARE(fact("Size"), QString("15 bytes, 1 line, lines end in LF"));
        REQUIRE(fact("Language").startsWith("PowerShell 7, run as pwsh"));
        UPDRAFT_COMPARE(fact("Arguments"), QString("[a b]"));
        UPDRAFT_COMPARE(fact("Machines"), QString("Build Mac"));
        UPDRAFT_COMPARE(review->reach(), QString("1 machine will run it"));
        REQUIRE(review->warnings().join(' ').contains("password or token"));
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "runFingerprint"), ScriptText::fingerprint("Write-Output 1\n"));
        world.look("run-0-review");
        review->copyFingerprint();
        UPDRAFT_COMPARE(QGuiApplication::clipboard()->text(), ScriptText::fingerprint("Write-Output 1\n"));
        REQUIRE(QuickLook::click(world.w(), "yes"));
        REQUIRE((got && got->answer == ScriptDesk::Confirmation::Answer::Run && !got->key.none() && !got->to.leaveOut));
        REQUIRE(!open(world.w(), "runSheet"));

        // many machines, or every one: their number is typed in
        QJsonArray many;

        for (int i = 0; i < 25; ++i)
        {
            many << QJsonObject
            {
                {
                    "id",
                    QString("%1").arg(i, 16, 16, QLatin1Char('0'))
                },
                {
                    "platform",
                    "linux-x64"
                },
                {
                    "presence",
                    "Online"
                }
            };
        }

        ScriptRunRequest all = one;
        all.target = {};
        all.target.all = true;
        ask(all, many);
        UPDRAFT_TRY(open(world.w(), "runSheet"), 5000);
        REQUIRE(review->counts());
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.type("runCounted", "25"); // as many as get it, whatever was counted before
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.type("runCounted", "2");
        REQUIRE(QuickLook::enabled(world.w(), "yes"));
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "runSeal"),
                        QString("Only these machines and whoever approves can read it."));
        REQUIRE((!QuickLook::item(world.w(), "missed") && !QuickLook::item(world.w(), "leaveOut")));
        world.look("run-1-everyone");
        REQUIRE(QuickLook::click(world.w(), "no"));
        REQUIRE(!got); // nothing is answered, so nothing is signed
        ask(all, {});  // whom the caller counted doesn't matter: the review looks for itself
        REQUIRE(
            (review->missed().isEmpty() && !review->canLeaveOut() && !review->leaveOut())); // each question starts anew
        REQUIRE(!review->whyNot().isEmpty());
        review->setCounted("0");
        REQUIRE(!review->whyNot().isEmpty());
        review->setCounted("2");
        UPDRAFT_COMPARE(review->whyNot(), QString());
        review->stage();
        REQUIRE((got && got->answer == ScriptDesk::Confirmation::Answer::Stage));

        ScriptWorld::noSavedKey();
        ask(one, world.client.machines());
        UPDRAFT_COMPARE(review->whyNot(), QString("Choose the approval key."));
        review->close();
    }

    // A script goes only to machines whose key somebody vouched for; the others are left out, or nobody gets it.
    void itGoesOnlyToMachinesThatCanReadIt()
    {
        ScriptWorld world;
        PrivateScripts* scripts = world.core.privateScripts();
        const auto say = [scripts](certs::EnrolledMachine::Standing pc)
        {
            PrivateScripts::Machines all;

            for (const char* id : { ScriptWorld::kMac, ScriptWorld::kPc })
            {
                certs::EnrolledMachine machine;
                machine.machine = id;
                machine.key = base::Crypto::generateKeyPair().publicKey;
                machine.access = "open";
                machine.standing = id == std::string(ScriptWorld::kPc) ? pc : certs::EnrolledMachine::Standing::Vouched;
                all.push_back(machine);
            }

            scripts->setMachines(all);
        };

        using Standing = certs::EnrolledMachine::Standing;
        ScriptEditorDesk* desk = opened(world);
        desk->source()->openText("sh", "echo hello\n", {});
        desk->target()->setKind(TargetModel::Everyone);
        test::Wait::wait(300); // the list it asked for when it opened
        say(Standing::Open);
        REQUIRE_MESSAGE(desk->missed().contains("Nobody has vouched for: Front desk"), qPrintable(desk->missed()));
        UPDRAFT_TRY(QuickLook::enabled(window(world), "run"), 5000);
        REQUIRE(QuickLook::click(window(world), "run"));
        UPDRAFT_TRY(open(window(world), "runSheet"), 5000); // in the window that is used, and only there
        REQUIRE(!open(world.w(), "runSheet"));
        RunReview* review = world.desk()->review();
        UPDRAFT_TRY(review->missed().isEmpty(), 10000); // it asked the server again, which knows better than this test
        say(Standing::Open);
        world.type(window(world), "runCounted", "2");
        REQUIRE((review->canLeaveOut() && !review->leaveOut() && !QuickLook::enabled(window(world), "yes") &&
                 review->whyNot().startsWith("Not every machine")));
        UPDRAFT_COMPARE(QuickLook::text(window(world), "runSeal"), QString("Encrypted for each machine."));
        world.look(window(world), "run-2-not-everyone");
        REQUIRE(QuickLook::click(window(world), "leaveOut"));
        REQUIRE(!QuickLook::enabled(window(world), "yes")); // one less gets it: the number typed is of another set
        review->setCounted("1");
        REQUIRE((review->leaveOut() && QuickLook::enabled(window(world), "yes")));
        UPDRAFT_COMPARE(QuickLook::text(window(world), "runSeal"),
                        QString("Only the machine and whoever approves can read it."));
        REQUIRE(QuickLook::item(window(world), "missed")); // still said, with the choice beside it
        say(Standing::Broken);                             // another key than the one vouched for
        REQUIRE((review->missed().contains("Not the key that was vouched for") && review->leaveOut()));
        say(Standing::Vouched); // somebody did, while this was open
        review->setCounted("2");
        REQUIRE((review->missed().isEmpty() && !review->canLeaveOut() && QuickLook::enabled(window(world), "yes") &&
                 !QuickLook::item(window(world), "missed")));
        review->close();

        desk->target()->choose({ false, {}, { ScriptWorld::kPc } });
        desk->run();
        UPDRAFT_TRY((review->missed().isEmpty() && open(window(world), "runSheet")), 10000);
        say(Standing::Open); // leaving out the only one would leave nobody
        REQUIRE((!review->canLeaveOut() && !QuickLook::item(window(world), "leaveOut") && !review->whyNot().isEmpty()));
        review->run();
        test::Wait::wait(200);
        UPDRAFT_COMPARE(world.sent(), 0);
        review->close();
    }

    // The exact script, its checks and arguments go into a plan; nothing is signed.
    void stagingTakesTheExactScript()
    {
        ScriptWorld world;
        std::optional<rollout::Plan> staged;
        std::function<void()> saved;
        const auto stage = [&](const rollout::Plan& p, std::function<void()> then)
        {
            staged = p;
            saved = std::move(then);
        };

        world.core.setStage(stage);
        ScriptEditorDesk* desk = opened(world);
        desk->source()->openText("bash", "echo \xC2\xA0 1", {});
        desk->setArguments("a \"b c\"");
        desk->checks()->setText("ok exit-code 0");
        desk->target()->setKind(TargetModel::Everyone);
        UPDRAFT_TRY(QuickLook::enabled(window(world), "stage"), 5000);
        REQUIRE(QuickLook::click(window(world), "stage"));
        REQUIRE(staged);
        UPDRAFT_COMPARE(staged->command->command.script.body, std::string("echo \xC2\xA0 1"));
        UPDRAFT_COMPARE(staged->command->command.script.args, (std::vector<std::string>{ "a", "b c" }));
        UPDRAFT_COMPARE(staged->command->command.script.checks.size(), std::size_t(1));
        UPDRAFT_COMPARE(staged->problem(), std::string());
        saved();
        REQUIRE(desk->said().contains("staged rollout"));
        staged.reset();
        desk->run();
        UPDRAFT_TRY(open(window(world), "runSheet"), 5000);
        world.desk()->review()->stage(); // the same from the question
        REQUIRE(staged);
        UPDRAFT_COMPARE(world.sent(), 0);

        // the plan itself is made in the console's window, which comes to the front
        world.made->desk()->setRolloutPlans(world.plans.get());
        window(world)->requestActivate();
        UPDRAFT_TRY(world.desk()->inEditor(), 5000);
        desk->stage();
        UPDRAFT_TRY((open(world.w(), "planSheet") && world.w()->isActive()), 5000);
        UPDRAFT_COMPARE(world.desk()->plan()->plan().command->command.script.body, std::string("echo \xC2\xA0 1"));
    }

    void aViewerReadsAndDoesNotRun()
    {
        ScriptWorld world;
        ScriptEditorDesk* desk = opened(world, { ScriptWorld::kMac });
        // the arguments and checks of a script the server holds are shown, not hidden
        fleet::Script script;

        script.checks =
        {
            {
                "x",
                fleet::ScriptCheck::Kind::Program,
                "/bin/evil",
                { "now" }
            }
        };

        world.core.scriptDesk()->openText(
            { "sh", "echo 1\n", ScriptDesk::originOf("cmd-1", ScriptOrigin::Source::Server), script },
            { ScriptWorld::kMac });
        UPDRAFT_COMPARE(editor(world), desk); // nothing was in the first tab
        REQUIRE(desk->source()->origin().contains("read them before you run it"));
        UPDRAFT_COMPARE(desk->checks()->rows()->rows()[0]["value"].toString(), QString("/bin/evil now"));
        UPDRAFT_COMPARE(desk->whyNotRun(), QString());
        world.core.scriptDesk()->openFix("Disk space", { "sh", "df -h\n" }, { ScriptWorld::kPc });
        REQUIRE((editor(world) != desk && desk->checks()->rows()->rows().size() == 1));
        desk = editor(world);
        REQUIRE(desk->source()->origin().contains("Read it before you run it"));
        REQUIRE(desk->checks()->rows()->rows().isEmpty()); // not those of the script before
        UPDRAFT_COMPARE(desk->target()->target().machines, std::vector<std::string>{ ScriptWorld::kPc });
        UPDRAFT_COMPARE(desk->reach(), QString::fromUtf8("0 machines will run it · 1 can't run sh and will refuse")
                                           .replace("sh", desk->source()->languages()[desk->source()->language()]));
        fleet_client::Session viewer;
        viewer.role = "viewer";
        world.core.session()->gate()->setSession(viewer);
        emit desk->changed();
        REQUIRE(!desk->whyNotRun().isEmpty());
        UPDRAFT_COMPARE(desk->whyNotRun(), world.core.session()->gate()->why("operator"));
        UPDRAFT_COMPARE(QuickLook::text(window(world), "whyNotRun"), desk->whyNotRun());
        REQUIRE(!QuickLook::enabled(window(world), "run"));
        REQUIRE(!QuickLook::enabled(window(world), "stage"));
        world.core.session()->gate()->setSession({});
        world.core.scriptDesk()->openText({ "sh", "df -h\n", {}, {} }, { ScriptWorld::kMac });
        desk = editor(world);
        desk->run();
        UPDRAFT_TRY(open(window(world), "runSheet"), 5000);
        world.desk()->signOut(); // the question goes, and nothing goes out without someone to ask as
        UPDRAFT_TRY(!desk->whyNotRun().isEmpty(), 5000);
        REQUIRE(!open(window(world), "runSheet"));
        REQUIRE(!QuickLook::enabled(window(world), "run"));
        REQUIRE(!QuickLook::enabled(window(world), "stage"));
        REQUIRE(desk->source()->body().startsWith("df")); // the text is the person's own
    }

    // The whole way: typed here, sealed and signed, relayed by a real server, verified and run by a real agent, and
    // back.
    void whatIsOnScreenIsWhatRuns()
    {
        FleetServer::Options options = ScriptWorld::options();
        options.http.maxRequest = 4 * 1024 * 1024;
        options.keepBodies = true;
        ScriptWorld world(options, false);
        Fixture fixture;
        fixture.publisher = world.me.who;
        fixture.fleet = world.me.fleet;
        std::string why;
        REQUIRE(fixture.init());
        world.me.saveKey();
        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.setPolicy(1, "1.0.0");
        AgentConfig cfg = fixture.config();
        cfg.report.url = world.base().toStdString() + "/v1/report";
        cfg.report.telemetry = true;
        cfg.report.commands = true;
        cfg.scripts.enabled = true;
        test::TestMachines::letIn(world.server, cfg.stateDir);
        const std::string os = base::Platform::osName(base::Platform::currentOs());

        for (const Probe& p : kProbes)
        {
            if (!fleet::ScriptLanguages::locate(p.id, os).empty())
            {
                cfg.scripts.interpreters.push_back(p.id);
            }
        }

        TestEngine agent(cfg);
        REQUIRE_MESSAGE(agent.start(&why), why);
        REQUIRE(runUntilIdle(agent));
        QTimer asks; // the agent asks for commands at each check
        const auto onTimeout = [&agent]
        {
            agent.checkNow();
        };

        QObject::connect(&asks, &QTimer::timeout, &asks, onTimeout);
        asks.start(250);
        QString me;
        UPDRAFT_TRY((test::Refresher::again(world.client),
                     [&]
                     {
                         for (const QJsonValue& m : world.client.machines())
                         {
                             if (m["id"].toString() != ScriptWorld::kMac && m["id"].toString() != ScriptWorld::kPc)
                             {
                                 me = m["id"].toString();
                             }
                         }

                         return !me.isEmpty();
                     }()),
                    20000);
        test::Vouching::by(world.me.fleet, world.me.who, world.server, me.toStdString());
        world.core.privateScripts()->refresh();
        UPDRAFT_TRY(world.core.privateScripts()->offer({ false, {}, { me.toStdString() } }, false).problem.isEmpty(),
                    20000);

        ScriptEditorDesk* scriptEditorDesk = opened(world, { me });
        QQuickWindow* in = window(world);
        ScriptDesk* desk = world.core.scriptDesk();
        const auto go = [&](const QByteArray& body)
        {
            const QString before = desk->lastCommand();
            REQUIRE(QuickLook::click(in, "run"));
            UPDRAFT_TRY(open(in, "runSheet"), 5000);
            UPDRAFT_COMPARE(world.desk()->review()->fingerprint(), ScriptText::fingerprint(body));
            typed(world, "typed while asking"); // must not reach the machine
            REQUIRE(QuickLook::click(in, "yes"));
            UPDRAFT_TRY(desk->lastCommand() != before, 20000);
        };

        const auto finished = [&]
        {
            UPDRAFT_TRY((scriptEditorDesk->live()->results().size() == 1 &&
                         scriptEditorDesk->live()->results().first()["final"].toBool()),
                        60000);
            UPDRAFT_TRY((scriptEditorDesk->board()->report().rows.size() == 1 &&
                         scriptEditorDesk->board()->report().complete() && !scriptEditorDesk->board()->working()),
                        30000);
        };

        const auto printed = [&scriptEditorDesk]
        {
            return scriptEditorDesk->live()->feed()->text().trimmed();
        };

        int ran = 0;

        for (const Probe& p : kProbes)
        {
            if (std::ranges::find(cfg.scripts.interpreters, p.id) == cfg.scripts.interpreters.end())
            {
                continue;
            }

            const QByteArray body = QByteArray(p.body) +
                                    QByteArray::fromStdString(fleet::ScriptLanguages::find(p.id)->lineComment) +
                                    " tab\t nbsp\xC2\xA0 caf\xC3\xA9 \xF0\x9F\x98\x80 no newline  ";
            UPDRAFT_COMPARE(scriptEditorDesk->source()->openText(p.id, body, {}), QString());
            go(body);
            finished();
            const QByteArray file =
                QByteArray::fromStdString(fleet::ScriptLanguages::fileBytes(p.id, body.toStdString()));
            UPDRAFT_TRY_COMPARE(printed(), ScriptText::fingerprint(file), 20000);
            ++ran;
        }

        MESSAGE("languages run end to end: " << ran);
        REQUIRE(ran > 0);
#ifdef _WIN32
        return; // what follows is written for sh
#endif

        if (!fleet::ScriptLanguages::locate("python3", os).empty())
        {
            // CRLF is kept too
            const QByteArray body =
                "import hashlib\r\nprint(hashlib.sha256(open(__file__, 'rb').read()).hexdigest())\r\n";
            scriptEditorDesk->source()->openText("python3", body, {});
            go(body);
            finished();
            UPDRAFT_TRY_COMPARE(printed(), ScriptText::fingerprint(body), 20000);
        }

        // again on the same machine: the same script does not ask, a changed one does
        const QByteArray quick = "echo the-secret-word\n";
        scriptEditorDesk->source()->openText("sh", quick, {});
        go(quick);
        finished();
        scriptEditorDesk->source()->openText("sh", quick, {});
        UPDRAFT_TRY(!scriptEditorDesk->againAsks(), 10000);
        QString before = desk->lastCommand();
        REQUIRE(QuickLook::click(in, "runAgain"));
        REQUIRE(!open(in, "runSheet"));
        UPDRAFT_TRY(desk->lastCommand() != before, 20000);
        finished();
        UPDRAFT_TRY(printed().contains("the-secret-word"), 20000);
        REQUIRE(scriptEditorDesk->live()->feed()->sealNote().contains("Opened with your key"));
        REQUIRE(!FleetServerTest::bodies(world.server).contains("the-secret-word")); // the server never saw it
        world.look(in, "editor-6-output");
        scriptEditorDesk->setTab(ScriptEditorDesk::Results);
        world.look(in, "editor-7-results");
        scriptEditorDesk->source()->openText("sh", "echo changed; sleep 60\n", {});
        REQUIRE(scriptEditorDesk->againAsks());
        before = desk->lastCommand();
        REQUIRE(QuickLook::click(in, "runAgain"));
        UPDRAFT_TRY(open(in, "runSheet"), 5000);
        REQUIRE(QuickLook::click(in, "yes"));
        UPDRAFT_TRY(desk->lastCommand() != before, 20000);
        // and Stop ends it: its own signed command, asked for in this window
        UPDRAFT_TRY(printed().contains("changed"), 20000);
        UPDRAFT_TRY(QuickLook::enabled(in, "stop"), 20000);
        // another tab sends one meanwhile: Stop and Run again are still about what each tab ran itself
        EditorTabs* tabs = world.made->editor()->tabs();
        const QString running = scriptEditorDesk->live()->command();
        tabs->startNew();
        ScriptEditorDesk* second = editor(world);
        REQUIRE((second != scriptEditorDesk && !second->ran() && !second->whyNotAgain().isEmpty() &&
                 !second->whyNotStopAll().isEmpty()));
        second->source()->openText("sh", "echo second\n", {});
        second->choose({ me });
        go("echo second\n");
        REQUIRE((second->live()->command() == desk->lastCommand() && scriptEditorDesk->live()->command() == running));
        world.look(in, "editor-8-tabs");
        REQUIRE(QuickLook::click(in, "tab0"));
        UPDRAFT_COMPARE(editor(world), scriptEditorDesk);
        UPDRAFT_TRY(QuickLook::enabled(in, "stop"), 20000);
        REQUIRE(QuickLook::click(in, "stop"));
        UPDRAFT_TRY(open(in, "approveSheet"), 5000);
        REQUIRE(!open(world.w(), "approveSheet"));
        REQUIRE(world.desk()->approving()->summary().startsWith("Stop the script (" + running + ")"));
        REQUIRE(QuickLook::click(in, "yes"));
        UPDRAFT_TRY(scriptEditorDesk->live()->results().first()["final"].toBool(), 30000);
        UPDRAFT_COMPARE(scriptEditorDesk->live()->results().first()["code"].toString(), QString("cancelled"));

        // the history has the same text, and opens it here with its label
        ScriptsDesk* past = world.desk()->scripts();
        world.desk()->setPlace(ConsoleDesk::Scripts);
        UPDRAFT_TRY(!past->script().isEmpty(), 20000);
        past->choose(running + "/" + me); // the newest may be the other tab's
        UPDRAFT_TRY(past->script().contains("changed"), 20000);
        past->edit();
        UPDRAFT_TRY(editor(world) != scriptEditorDesk, 5000); // beside what was open
        scriptEditorDesk = editor(world);
        REQUIRE(scriptEditorDesk->target()->target().isEmpty()); // nobody is chosen in a new tab
        scriptEditorDesk->choose({ me });
        UPDRAFT_TRY(scriptEditorDesk->source()->origin().contains("Approved by this console"), 5000);
        UPDRAFT_COMPARE(scriptEditorDesk->source()->body(), QByteArray("echo changed; sleep 60\n"));
        typed(world, "x");
        REQUIRE(scriptEditorDesk->source()->origin().endsWith("Edited since."));

        if (!fleet::ScriptLanguages::locate("osascript", os).empty())
        {
            // a language the owner has not allowed is refused, and it says so
            scriptEditorDesk->source()->openText("osascript", "return 1\n", {});
            go("return 1\n");
            finished();
            UPDRAFT_COMPARE(scriptEditorDesk->board()->report().rows[0].stateText(),
                            std::string("Refused (this language is off there)"));
        }

        scriptEditorDesk->source()->openText("sh", "echo no\n", {}); // stop at the question: nothing is sent
        before = desk->lastCommand();
        scriptEditorDesk->run();
        UPDRAFT_TRY(open(in, "runSheet"), 5000);
        REQUIRE(QuickLook::click(in, "no"));
        test::Wait::wait(300);
        UPDRAFT_COMPARE(desk->lastCommand(), before);
    }
};

UPDRAFT_CASE(TstEditorQuick, filesKeepTheirBytesAndLanguage)
UPDRAFT_CASE(TstEditorQuick, unsavedTextIsAskedAboutAndSurvivesACrash)
UPDRAFT_CASE(TstEditorQuick, warningsTheSizeAndTheLimitsAreShown)
UPDRAFT_CASE(TstEditorQuick, whoItIsForIsChosenByAPerson)
UPDRAFT_CASE(TstEditorQuick, theKeysWorkWithTheMenusInTheWindow)
UPDRAFT_CASE(TstEditorQuick, theConfirmationRules)
UPDRAFT_CASE(TstEditorQuick, itGoesOnlyToMachinesThatCanReadIt)
UPDRAFT_CASE(TstEditorQuick, stagingTakesTheExactScript)
UPDRAFT_CASE(TstEditorQuick, aViewerReadsAndDoesNotRun)
UPDRAFT_CASE(TstEditorQuick, whatIsOnScreenIsWhatRuns)
