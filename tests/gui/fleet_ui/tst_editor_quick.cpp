// The script editor and the question before a run in the Qt Quick console: text that comes back byte for byte, files and
// recovery, who a run reaches, the rules for asking, and whole runs through a real fleet server and a real agent.
// UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "../support/GuiTestNetwork.h"
#include "../../agent/AgentFixture.h"
#include "ScriptWorld.h"
#include "updraft/fleet_ui/ApprovedScripts.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/quick_style/Engine.h"

#include <QClipboard>
#include <QElapsedTimer>
#include <QGuiApplication>

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Json;
using code_edit::ScriptText;
using test::QuickLook;
using test::ScriptWorld;
using Eol = ScriptText::Eol;

namespace
{

// Prints the SHA-256 of its own file: the script's proof of which bytes ran.
struct Probe
{
    const char *id, *body;
};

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

} // namespace

class TstEditorQuick
{
public:
    void filesKeepTheirBytesAndLanguage()
    {
        ScriptWorld w;
        ScriptEditorDesk* e = opened(w);
        ScriptSource* s = e->source();
        UPDRAFT_COMPARE(s->interpreter(), QString("bash"));

        for (const QByteArray& b :
             {
                 QByteArray(""), QByteArray("x"), QByteArray("a\nb\n"), QByteArray("a\r\nb\r\n"), QByteArray("a\r\nb"),
                 QByteArray("\n\n"), QByteArray("tab\there  \n"), QByteArray("nbsp\xC2\xA0 and \xE2\x80\xA8 sep"),
                 QByteArray("caf\xC3\xA9 \xF0\x9F\x98\x80"), QByteArray("\xE2\x80\xAE rtl \xE2\x80\x8B"),
                 QByteArray("\x01\x1b[0m\x7f")
             })
        {
            UPDRAFT_COMPARE(s->openText("sh", b, {}), QString());
            REQUIRE_MESSAGE(s->body() == b,
                            (b.toHex() + " " + s->body().toHex()).toStdString()); // through the real text area
        }

        const auto in = [&](const char* name)
        {
            return w.dir.filePath(name);
        };

        const QByteArray bytes = "\xEF\xBB\xBFWrite-Output 1\r\nWrite-Output \xC2\xA0 2";
        REQUIRE(updraft::test::writeFile(in("a.ps1"), bytes));
        UPDRAFT_COMPARE(s->openFile(in("a.ps1"), s->interpreter()), QString());
        UPDRAFT_COMPARE(s->interpreter(), QString("powershell"));
        REQUIRE(s->eol() == Eol::Crlf);
        REQUIRE(s->origin().contains("byte order mark"));
        REQUIRE(!s->modified());
        UPDRAFT_COMPARE(s->body(), bytes.mid(3)); // what is signed
        REQUIRE(s->saveTo(in("b.ps1")));
        UPDRAFT_COMPARE(updraft::test::readAll(in("b.ps1")), bytes); // what is saved
        REQUIRE(updraft::test::writeFile(in("c.sh"), "#!/usr/bin/perl\nprint 1;\n"));
        UPDRAFT_COMPARE(s->openFile(in("c.sh"), s->interpreter()), QString());
        UPDRAFT_COMPARE(s->interpreter(), QString("perl")); // the first line wins
        s->setInterpreter("ruby");                          // and a person over both
        UPDRAFT_COMPARE(s->interpreter(), QString("ruby"));
        UPDRAFT_COMPARE(s->languages()[s->language()], QString("Ruby"));
        REQUIRE(updraft::test::writeFile(in("mixed.sh"), "a\r\nb\nc\n"));
        s->openFile(in("mixed.sh"), s->interpreter());
        REQUIRE(s->modified()); // it is no longer the file's text, and says so
        REQUIRE(s->origin().contains("different ways"));
        REQUIRE(updraft::test::writeFile(in("bad.sh"), QByteArray("\xFF\xFE"
                                                                  "a\0",
                                                                  4)));
        REQUIRE(s->openFile(in("bad.sh"), s->interpreter()).contains("UTF-16"));
        REQUIRE(!s->openFile(in("none.sh"), s->interpreter()).isEmpty());
        UPDRAFT_COMPARE(s->drafts().recent(), (QStringList{ in("mixed.sh"), in("c.sh"), in("b.ps1"), in("a.ps1") }));
        UPDRAFT_COMPARE(int(w.made->editor()->tabs()->recent().size()), 4);
        s->newScript("cmd", "@echo off\r\n");
        REQUIRE(s->eol() == Eol::Crlf);
        UPDRAFT_COMPARE(s->body(), QByteArray("@echo off\r\n"));
        s->setLineEnd(0);
        UPDRAFT_COMPARE(s->body(), QByteArray("@echo off\n"));
        REQUIRE(s->modified());
        s->newScript("cmd");
        REQUIRE(s->eol() == Eol::Crlf); // a new batch file gets CRLF
        s->newScript("sh");
        REQUIRE(s->eol() == Eol::Lf);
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
            ScriptWorld w;
            store = w.dir.filePath("drafts");
            ScriptEditorDesk* e = opened(w);
            ScriptSource* s = e->source();
            QQuickWindow* in = window(w);
            s->newScript("python3");
            typed(w, QString::fromUtf8("token = 'abc'\xC2\xA0\n\xC2\xA0"));
            UPDRAFT_TRY_COMPARE(drafts().size(), qsizetype(1), 10000);
            const QString draft = store + "/" + drafts().first();
#ifndef Q_OS_WIN
            UPDRAFT_COMPARE(int(QFile::permissions(draft) & 0x0077), 0); // the owner's alone
#endif
            w.made->editor()->tabs()->close(0); // the only tab, so the window
            UPDRAFT_TRY(open(in, "unsavedSheet"), 5000);
            w.look(in, "editor-4-unsaved");
            REQUIRE(QuickLook::click(in, "no"));
            REQUIRE(s->body().startsWith("token"));
            in->close(); // Cancel keeps it open
            UPDRAFT_TRY(open(in, "unsavedSheet"), 5000);
            REQUIRE(in->isVisible());
            REQUIRE(QuickLook::click(in, "no"));
            REQUIRE(in->isVisible());

            { // another console leaves a draft alone whose editor is open
                ScriptDrafts other(store);
                REQUIRE(!other.recover().has_value());
            }

            // Save asks for a name; none given, and it stays as it is
            s->setAskSave(
                [](const QString&)
                {
                    return QString();
                });
            in->close();
            UPDRAFT_TRY(open(in, "unsavedSheet"), 5000);
            REQUIRE(QuickLook::click(in, "yes"));
            REQUIRE((in->isVisible() && s->modified()));
            // another script from the console gets a tab of its own
            w.core.scriptDesk()->openText({ "sh", "echo other\n", "From elsewhere.", {} });
            UPDRAFT_COMPARE(w.made->editor()->tabs()->rowCount(), 2);
            REQUIRE((editor(w)->source()->body() == "echo other\n" && s->body().startsWith("token")));
            // the crash: the draft is left behind by an editor that is gone
            REQUIRE(QFile::copy(draft, kept.filePath("kept")));
            in->close();
            UPDRAFT_TRY(open(in, "unsavedSheet"), 5000);
            REQUIRE(QuickLook::click(in, "link"));
            UPDRAFT_TRY(!in->isVisible(), 5000);
            UPDRAFT_COMPARE(drafts().size(), qsizetype(0)); // thrown away on purpose: gone
            REQUIRE(!w.desk()->inEditor());
        }

        ScriptWorld w;
        store = w.dir.filePath("drafts");
        REQUIRE(QDir().mkpath(store));
        REQUIRE(QFile::copy(kept.filePath("kept"), store + "/dead.draft"));
        REQUIRE(QFile::copy(kept.filePath("kept"), store + "/dead2.draft"));
        ScriptSource* s = opened(w)->source();
        UPDRAFT_COMPARE(w.made->editor()->tabs()->rowCount(), 2); // each has its tab, and there is no empty one
        w.made->editor()->tabs()->close(1);
        w.made->editor()->desk()->source()->answer(ScriptSource::Discard);
        UPDRAFT_COMPARE(w.made->editor()->tabs()->rowCount(), 1);
        UPDRAFT_COMPARE(s->interpreter(), QString("python3"));
        REQUIRE(s->body().startsWith("token = 'abc'"));
        REQUIRE(s->body().endsWith("\xC2\xA0"));
        REQUIRE(s->modified());
        REQUIRE(s->origin().contains("Recovered"));
        REQUIRE(s->saveTo(w.dir.filePath("saved.py")));
        UPDRAFT_COMPARE(drafts().size(), qsizetype(0)); // saved: no copy stays behind
        window(w)->close();
        REQUIRE(!window(w)->isVisible());
        opened(w); // the same script is still there
        REQUIRE(s->body().startsWith("token"));
    }

    void warningsTheSizeAndTheLimitsAreShown()
    {
        ScriptWorld w;
        ScriptEditorDesk* e = opened(w, { ScriptWorld::kMac, ScriptWorld::kPc });
        ScriptSource* s = e->source();
        s->openText("zsh", "#!/bin/bash\r\npassword=hunter22\r\n", {});
        const auto has = [e](const QString& text)
        {
            for (const QVariantMap& r : e->warnings()->rows())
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
        UPDRAFT_COMPARE(e->tabs().first(), QString("Warnings (4)"));
        UPDRAFT_COMPARE(e->whyNotRun(), QString()); // advice only
        QString second;

        for (const QVariantMap& r : e->warnings()->rows())
        {
            if (r["line"].toInt() == 2)
            {
                second = "warning" + r["key"].toString();
            }
        }

        UPDRAFT_TRY(QuickLook::item(window(w), second), 5000);
        REQUIRE(QuickLook::click(window(w), second));
        UPDRAFT_COMPARE(s->document()->line(), 2);
        const auto full = [&](const QByteArray& body)
        {
            s->openText("sh", body, {});
            UPDRAFT_TRY(e->size().startsWith(QString::number(double(body.size()) / 1024, 'f', 1)), 5000);
            QTest::qWait(250);
            return e->fullness();
        };

        UPDRAFT_COMPARE(full(QByteArray(48 * 1024, 'x')), 100);
        UPDRAFT_COMPARE(e->whyNotRun(), QString());
        REQUIRE(full(QByteArray(48 * 1024 + 1, 'x')) > 100);
        REQUIRE(e->whyNotRun().contains("Too large"));
        REQUIRE(!QuickLook::enabled(window(w), "run"));
        REQUIRE(full(QByteArray(40 * 1024, '"')) > 100); // fits as text, not once written as JSON
        REQUIRE(e->size().startsWith("40.0 of 48 KiB"));
        REQUIRE(!QuickLook::enabled(window(w), "run"));
        REQUIRE(full("echo\n") < 5);

        // the limits: each problem at its field, and nothing goes out with one
        e->setArguments("--role \"two words");
        REQUIRE(!e->argumentsProblem().isEmpty());
        UPDRAFT_COMPARE(e->whyNotRun(), e->argumentsProblem());
        e->setArguments("--role \"two words\"");
        w.type(window(w), "editorLimit", "0");
        REQUIRE(!e->limitProblem().isEmpty());
        REQUIRE(!QuickLook::enabled(window(w), "run"));
        w.type(window(w), "editorLimit", "10");
        e->checks()->add();
        const QString first = e->checks()->rows()->rows()[0]["key"].toString();
        e->checks()->setValue(first, "zero");
        UPDRAFT_COMPARE(e->checks()->rows()->rows()[0]["problem"].toString(),
                        QString("An exit code is a whole number."));
        w.look(window(w), "editor-2-problems");
        e->checks()->setValue(first, "0");
        e->checks()->add();
        const QString other = e->checks()->rows()->rows()[1]["key"].toString();
        e->checks()->setKind(other, 3);
        e->checks()->setValue(other, "bin/test");
        REQUIRE(e->whyNotRun().contains("whole path"));
        e->checks()->setValue(other, "/bin/test -d \"/a b\"");
        e->checks()->setName(other, "check-1");
        REQUIRE(e->whyNotRun().contains("has this name"));
        e->checks()->setName(other, "up");
        UPDRAFT_COMPARE(e->whyNotRun(), QString());
        QString why;
        const auto r = e->request(&why);
        REQUIRE(r);
        UPDRAFT_COMPARE(r->script.args, (std::vector<std::string>{ "--role", "two words" }));
        UPDRAFT_COMPARE(r->script.timeoutSec, 600);
        UPDRAFT_COMPARE(r->validMinutes, 60);
        UPDRAFT_COMPARE(r->script.checks[1].args, (std::vector<std::string>{ "-d", "/a b" }));
        e->setLimits(r->script); // there and back
        UPDRAFT_COMPARE(e->request(&why)->script.args, r->script.args);
        UPDRAFT_COMPARE(e->request(&why)->script.checks[1].args, r->script.checks[1].args);

        s->openText("sh", "if true; then\n", {});
        e->checkSyntax();
        UPDRAFT_TRY(e->said() != QString::fromUtf8("Checking…"), 20000);
        s->openText("perl", "BEGIN { die }", {});
        e->checkSyntax();
        UPDRAFT_TRY(e->said().startsWith("Not checked."), 20000);

        QByteArray body; // the largest script stays quick to edit

        while (body.size() < 47 * 1024)
        {
            body += "if [ \"$x\" = 'y' ]; then echo ${x} | grep -v \"a b\"; fi # note\n";
        }

        QElapsedTimer t;
        t.start();
        s->openText("bash", body, {});

        for (int i = 0; i < 20; ++i)
        {
            typed(w, "x");
        }

        s->openText("perl", QByteArray(47 * 1024, '/'), {});
        typed(w, "s{(");
        QuickLook::settle();
        REQUIRE_MESSAGE(t.elapsed() < 15000, t.elapsed());
    }

    void whoItIsForIsChosenByAPerson()
    {
        ScriptWorld w;
        ScriptEditorDesk* e = opened(w);
        QQuickWindow* in = window(w);
        w.look(in, "editor-0-empty");
        e->source()->openText(
            "bash", kClean,
            "From the Scripts page (cmd-1a2b). Approved by this console: this is the text it approved.");
        REQUIRE(e->target()->target().isEmpty()); // nobody to start with
        UPDRAFT_COMPARE(e->whyNotRun(), QString("Choose who it is for."));
        REQUIRE(!QuickLook::enabled(in, "run"));
        w.desk()->machines()->list()->choose(ScriptWorld::kMac);
        e->look();
        UPDRAFT_COMPARE(e->selection(), 1);
        REQUIRE(QuickLook::click(in, "useSelection"));
        UPDRAFT_COMPARE(e->target()->target().machines, std::vector<std::string>{ ScriptWorld::kMac });
        UPDRAFT_COMPARE(e->reach(), QString("1 machine will run it"));
        w.client.refresh(); // a poll keeps the choice
        test::Wait::wait(300);
        UPDRAFT_COMPARE(e->target()->target().machines, std::vector<std::string>{ ScriptWorld::kMac });
        UPDRAFT_COMPARE(e->whyNotRun(), QString());
        e->source()->document()->goToLine(7);
        w.look(in, "editor-1-script");
        QObject* finder = QuickLook::item(in, "script");
        REQUIRE(finder);
        in->setProperty("menus", true); // as it is where there is no menu bar
        QuickLook::settle();
        REQUIRE(QuickLook::click(in, "editMenu"));
        UPDRAFT_TRY(QuickLook::item(in, "menuFind"), 5000);
        REQUIRE(QuickLook::click(in, "menuFind"));
        UPDRAFT_TRY(QuickLook::item(in, "findWhat"), 5000);
        w.type(in, "findWhat", "dir");
        UPDRAFT_COMPARE(QuickLook::text(in, "findSaid"), QString("4 found"));
        REQUIRE(QuickLook::click(in, "editMenu"));
        UPDRAFT_TRY(QuickLook::item(in, "menuReplace"), 5000);
        REQUIRE(QuickLook::click(in, "menuReplace"));
        UPDRAFT_TRY(QuickLook::item(in, "replaceAll"), 5000);
        w.look(in, "editor-3-find");
        QTest::keyClick(in, Qt::Key_Escape);
        REQUIRE(!QuickLook::item(in, "findWhat"));
        REQUIRE(QuickLook::item(in, "script")->hasActiveFocus());
        QTest::keyClick(in, Qt::Key_F6); // out of the text, where Tab indents
        REQUIRE(!QuickLook::item(in, "script")->hasActiveFocus());
        REQUIRE(QuickLook::click(in, "fileMenu"));
        w.look(in, "editor-5-menu");
        QTest::keyClick(in, Qt::Key_Escape);

        // who can't be sent a script is said here, and what to do about it is asked before it is signed
        REQUIRE(!QuickLook::item(in, "missed"));
        test::Wait::wait(300); // the list it asked for when it opened
        w.core.privateScripts()->setMachines({});
        UPDRAFT_TRY(QuickLook::item(in, "missed"), 5000);
        REQUIRE(e->missed().contains("Not in the fleet"));
        REQUIRE(!QuickLook::item(in, "leaveOut"));
    }

    void theKeysWorkWithTheMenusInTheWindow()
    {
        ScriptWorld w;
        EditorTabs docs(&w.core, w.dir.filePath("keys"));
        const auto in = quick_style::Engine::shared().window("Updraft.Fleet", "EditorMain",
                                                             {
                                                                 { "docs", QVariant::fromValue(&docs) },
                                                                 { "fleet", QVariant::fromValue(w.desk()) },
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
        w.type(in.get(), "findWhat", "dir");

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
        { // and once they were
            REQUIRE(QuickLook::click(in.get(), menu));
            test::Wait::wait(100);
            press(Qt::Key_Escape, {});
            test::Wait::wait(100);
        }

        press(Qt::Key_F, Qt::ControlModifier | Qt::AltModifier);
        UPDRAFT_TRY(shown("replaceAll"), 5000);
        int asked = 0;
        docs.desk()->source()->setAskSave(
            [&asked](const QString&)
            {
                ++asked;
                return QString();
            });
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
        ScriptWorld w;
        RunReview* r = w.desk()->review();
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
            r->ask(
            {
                q, ScriptReach::of(machines, q.target, QString::fromStdString(q.script.interpreter)),
                fleet::ScriptLint::check(q.script.interpreter, "password=hunter22"), true
            },
                   [&got](const ScriptDesk::Confirmation& c)
                   {
                       got = c;
                   });
        };

        const auto fact = [r](const char* name)
        {
            for (const QVariant& f : r->facts())
            {
                if (f.toMap()["name"] == QLatin1String(name))
                {
                    return f.toMap()["value"].toString();
                }
            }

            return QString("(none)");
        };

        ask(one, w.client.machines());
        UPDRAFT_TRY(open(w.w(), "runSheet"), 5000);
        UPDRAFT_COMPARE(r->whyNot(), QString());
        REQUIRE(!r->counts());
        UPDRAFT_COMPARE(fact("Script"), QString("<b>fix</b>.ps1"));
        UPDRAFT_COMPARE(fact("Size"), QString("15 bytes, 1 line, lines end in LF"));
        REQUIRE(fact("Language").startsWith("PowerShell 7, run as pwsh"));
        UPDRAFT_COMPARE(fact("Arguments"), QString("[a b]"));
        UPDRAFT_COMPARE(fact("Machines"), QString("Build Mac"));
        UPDRAFT_COMPARE(r->reach(), QString("1 machine will run it"));
        REQUIRE(r->warnings().join(' ').contains("password or token"));
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "runFingerprint"), ScriptText::fingerprint("Write-Output 1\n"));
        w.look("run-0-review");
        r->copyFingerprint();
        UPDRAFT_COMPARE(QGuiApplication::clipboard()->text(), ScriptText::fingerprint("Write-Output 1\n"));
        REQUIRE(QuickLook::click(w.w(), "yes"));
        REQUIRE((got && got->answer == ScriptDesk::Confirmation::Answer::Run && !got->key.none() && !got->to.leaveOut));
        REQUIRE(!open(w.w(), "runSheet"));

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
        UPDRAFT_TRY(open(w.w(), "runSheet"), 5000);
        REQUIRE(r->counts());
        REQUIRE(!QuickLook::enabled(w.w(), "yes"));
        w.type("runCounted", "25"); // as many as get it, whatever was counted before
        REQUIRE(!QuickLook::enabled(w.w(), "yes"));
        w.type("runCounted", "2");
        REQUIRE(QuickLook::enabled(w.w(), "yes"));
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "runSeal"),
                        QString("Only these machines and whoever approves can read it."));
        REQUIRE((!QuickLook::item(w.w(), "missed") && !QuickLook::item(w.w(), "leaveOut")));
        w.look("run-1-everyone");
        REQUIRE(QuickLook::click(w.w(), "no"));
        REQUIRE(!got); // nothing is answered, so nothing is signed
        ask(all, {});  // whom the caller counted doesn't matter: the review looks for itself
        REQUIRE((r->missed().isEmpty() && !r->canLeaveOut() && !r->leaveOut())); // each question starts anew
        REQUIRE(!r->whyNot().isEmpty());
        r->setCounted("0");
        REQUIRE(!r->whyNot().isEmpty());
        r->setCounted("2");
        UPDRAFT_COMPARE(r->whyNot(), QString());
        r->stage();
        REQUIRE((got && got->answer == ScriptDesk::Confirmation::Answer::Stage));

        ScriptWorld::noSavedKey();
        ask(one, w.client.machines());
        UPDRAFT_COMPARE(r->whyNot(), QString("Choose the approval key."));
        r->close();
    }

    // A script goes only to machines whose key somebody vouched for; the others are left out, or nobody gets it.
    void itGoesOnlyToMachinesThatCanReadIt()
    {
        ScriptWorld w;
        PrivateScripts* scripts = w.core.privateScripts();
        const auto say = [scripts](certs::EnrolledMachine::Standing pc)
        {
            PrivateScripts::Machines all;

            for (const char* id : { ScriptWorld::kMac, ScriptWorld::kPc })
            {
                certs::EnrolledMachine m;
                m.machine = id;
                m.key = base::Crypto::generateKeyPair().publicKey;
                m.access = "open";
                m.standing = id == std::string(ScriptWorld::kPc) ? pc : certs::EnrolledMachine::Standing::Vouched;
                all.push_back(m);
            }

            scripts->setMachines(all);
        };

        using Standing = certs::EnrolledMachine::Standing;
        ScriptEditorDesk* e = opened(w);
        e->source()->openText("sh", "echo hello\n", {});
        e->target()->setKind(TargetModel::Everyone);
        test::Wait::wait(300); // the list it asked for when it opened
        say(Standing::Open);
        REQUIRE_MESSAGE(e->missed().contains("Nobody has vouched for: Front desk"), qPrintable(e->missed()));
        UPDRAFT_TRY(QuickLook::enabled(window(w), "run"), 5000);
        REQUIRE(QuickLook::click(window(w), "run"));
        UPDRAFT_TRY(open(window(w), "runSheet"), 5000); // in the window that is used, and only there
        REQUIRE(!open(w.w(), "runSheet"));
        RunReview* r = w.desk()->review();
        UPDRAFT_TRY(r->missed().isEmpty(), 10000); // it asked the server again, which knows better than this test
        say(Standing::Open);
        w.type(window(w), "runCounted", "2");
        REQUIRE((r->canLeaveOut() && !r->leaveOut() && !QuickLook::enabled(window(w), "yes") &&
                 r->whyNot().startsWith("Not every machine")));
        UPDRAFT_COMPARE(QuickLook::text(window(w), "runSeal"), QString("Encrypted for each machine."));
        w.look(window(w), "run-2-not-everyone");
        REQUIRE(QuickLook::click(window(w), "leaveOut"));
        REQUIRE(!QuickLook::enabled(window(w), "yes")); // one less gets it: the number typed is of another set
        r->setCounted("1");
        REQUIRE((r->leaveOut() && QuickLook::enabled(window(w), "yes")));
        UPDRAFT_COMPARE(QuickLook::text(window(w), "runSeal"),
                        QString("Only the machine and whoever approves can read it."));
        REQUIRE(QuickLook::item(window(w), "missed")); // still said, with the choice beside it
        say(Standing::Broken);                         // another key than the one vouched for
        REQUIRE((r->missed().contains("Not the key that was vouched for") && r->leaveOut()));
        say(Standing::Vouched); // somebody did, while this was open
        r->setCounted("2");
        REQUIRE((r->missed().isEmpty() && !r->canLeaveOut() && QuickLook::enabled(window(w), "yes") &&
                 !QuickLook::item(window(w), "missed")));
        r->close();

        e->target()->choose({ false, {}, { ScriptWorld::kPc } });
        e->run();
        UPDRAFT_TRY((r->missed().isEmpty() && open(window(w), "runSheet")), 10000);
        say(Standing::Open); // leaving out the only one would leave nobody
        REQUIRE((!r->canLeaveOut() && !QuickLook::item(window(w), "leaveOut") && !r->whyNot().isEmpty()));
        r->run();
        test::Wait::wait(200);
        UPDRAFT_COMPARE(w.sent(), 0);
        r->close();
    }

    // The exact script, its checks and arguments go into a plan; nothing is signed.
    void stagingTakesTheExactScript()
    {
        ScriptWorld w;
        std::optional<rollout::Plan> staged;
        std::function<void()> saved;
        w.core.setStage(
            [&](const rollout::Plan& p, std::function<void()> then)
            {
                staged = p;
                saved = std::move(then);
            });
        ScriptEditorDesk* e = opened(w);
        e->source()->openText("bash", "echo \xC2\xA0 1", {});
        e->setArguments("a \"b c\"");
        e->checks()->setText("ok exit-code 0");
        e->target()->setKind(TargetModel::Everyone);
        UPDRAFT_TRY(QuickLook::enabled(window(w), "stage"), 5000);
        REQUIRE(QuickLook::click(window(w), "stage"));
        REQUIRE(staged);
        UPDRAFT_COMPARE(staged->command->command.script.body, std::string("echo \xC2\xA0 1"));
        UPDRAFT_COMPARE(staged->command->command.script.args, (std::vector<std::string>{ "a", "b c" }));
        UPDRAFT_COMPARE(staged->command->command.script.checks.size(), std::size_t(1));
        UPDRAFT_COMPARE(staged->problem(), std::string());
        saved();
        REQUIRE(e->said().contains("staged rollout"));
        staged.reset();
        e->run();
        UPDRAFT_TRY(open(window(w), "runSheet"), 5000);
        w.desk()->review()->stage(); // the same from the question
        REQUIRE(staged);
        UPDRAFT_COMPARE(w.sent(), 0);

        // the plan itself is made in the console's window, which comes to the front
        w.made->desk()->setRolloutPlans(w.plans.get());
        window(w)->requestActivate();
        UPDRAFT_TRY(w.desk()->inEditor(), 5000);
        e->stage();
        UPDRAFT_TRY((open(w.w(), "planSheet") && w.w()->isActive()), 5000);
        UPDRAFT_COMPARE(w.desk()->plan()->plan().command->command.script.body, std::string("echo \xC2\xA0 1"));
    }

    void aViewerReadsAndDoesNotRun()
    {
        ScriptWorld w;
        ScriptEditorDesk* e = opened(w, { ScriptWorld::kMac });
        // the arguments and checks of a script the server holds are shown, not hidden
        fleet::Script s;

        s.checks =
        {
            {
                "x",
                fleet::ScriptCheck::Kind::Program,
                "/bin/evil",
                { "now" }
            }
        };

        w.core.scriptDesk()->openText(
            { "sh", "echo 1\n", ScriptDesk::originOf("cmd-1", ScriptOrigin::Source::Server), s },
            { ScriptWorld::kMac });
        UPDRAFT_COMPARE(editor(w), e); // nothing was in the first tab
        REQUIRE(e->source()->origin().contains("read them before you run it"));
        UPDRAFT_COMPARE(e->checks()->rows()->rows()[0]["value"].toString(), QString("/bin/evil now"));
        UPDRAFT_COMPARE(e->whyNotRun(), QString());
        w.core.scriptDesk()->openFix("Disk space", { "sh", "df -h\n" }, { ScriptWorld::kPc });
        REQUIRE((editor(w) != e && e->checks()->rows()->rows().size() == 1));
        e = editor(w);
        REQUIRE(e->source()->origin().contains("Read it before you run it"));
        REQUIRE(e->checks()->rows()->rows().isEmpty()); // not those of the script before
        UPDRAFT_COMPARE(e->target()->target().machines, std::vector<std::string>{ ScriptWorld::kPc });
        UPDRAFT_COMPARE(e->reach(), QString::fromUtf8("0 machines will run it · 1 can't run sh and will refuse")
                                        .replace("sh", e->source()->languages()[e->source()->language()]));
        fleet_client::Session viewer;
        viewer.role = "viewer";
        w.core.session()->gate()->setSession(viewer);
        emit e->changed();
        REQUIRE(!e->whyNotRun().isEmpty());
        UPDRAFT_COMPARE(e->whyNotRun(), w.core.session()->gate()->why("operator"));
        UPDRAFT_COMPARE(QuickLook::text(window(w), "whyNotRun"), e->whyNotRun());
        REQUIRE(!QuickLook::enabled(window(w), "run"));
        REQUIRE(!QuickLook::enabled(window(w), "stage"));
        w.core.session()->gate()->setSession({});
        w.core.scriptDesk()->openText({ "sh", "df -h\n", {}, {} }, { ScriptWorld::kMac });
        e = editor(w);
        e->run();
        UPDRAFT_TRY(open(window(w), "runSheet"), 5000);
        w.desk()->signOut(); // the question goes, and nothing goes out without someone to ask as
        UPDRAFT_TRY(!e->whyNotRun().isEmpty(), 5000);
        REQUIRE(!open(window(w), "runSheet"));
        REQUIRE(!QuickLook::enabled(window(w), "run"));
        REQUIRE(!QuickLook::enabled(window(w), "stage"));
        REQUIRE(e->source()->body().startsWith("df")); // the text is the person's own
    }

    // The whole way: typed here, sealed and signed, relayed by a real server, verified and run by a real agent, and back.
    void whatIsOnScreenIsWhatRuns()
    {
        FleetServer::Options o = ScriptWorld::options();
        o.http.maxRequest = 4 * 1024 * 1024;
        o.keepBodies = true;
        ScriptWorld w(o, false);
        Fixture f;
        f.publisher = w.me.who;
        f.fleet = w.me.fleet;
        std::string why;
        REQUIRE(f.init());
        w.me.saveKey();
        f.publish("1.0.0", f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.report.url = w.base().toStdString() + "/v1/report";
        cfg.report.telemetry = true;
        cfg.report.commands = true;
        cfg.scripts.enabled = true;
        test::TestMachines::letIn(w.server, cfg.stateDir);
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
        QObject::connect(&asks, &QTimer::timeout, &asks,
                         [&agent]
                         {
                             agent.checkNow();
                         });
        asks.start(250);
        QString me;
        UPDRAFT_TRY((w.client.refresh(),
                     [&]
                     {
                         for (const QJsonValue& m : w.client.machines())
                         {
                             if (m["id"].toString() != ScriptWorld::kMac && m["id"].toString() != ScriptWorld::kPc)
                             {
                                 me = m["id"].toString();
                             }
                         }

                         return !me.isEmpty();
                     }()),
                    20000);
        test::Vouching::by(w.me.fleet, w.me.who, w.server, me.toStdString());
        w.core.privateScripts()->refresh();
        UPDRAFT_TRY(w.core.privateScripts()->offer({ false, {}, { me.toStdString() } }, false).problem.isEmpty(),
                    20000);

        ScriptEditorDesk* e = opened(w, { me });
        QQuickWindow* in = window(w);
        ScriptDesk* desk = w.core.scriptDesk();
        const auto go = [&](const QByteArray& body)
        {
            const QString before = desk->lastCommand();
            REQUIRE(QuickLook::click(in, "run"));
            UPDRAFT_TRY(open(in, "runSheet"), 5000);
            UPDRAFT_COMPARE(w.desk()->review()->fingerprint(), ScriptText::fingerprint(body));
            typed(w, "typed while asking"); // must not reach the machine
            REQUIRE(QuickLook::click(in, "yes"));
            UPDRAFT_TRY(desk->lastCommand() != before, 20000);
        };

        const auto finished = [&]
        {
            UPDRAFT_TRY((e->live()->results().size() == 1 && e->live()->results().first()["final"].toBool()), 60000);
            UPDRAFT_TRY(
                (e->board()->report().rows.size() == 1 && e->board()->report().complete() && !e->board()->working()),
                30000);
        };

        const auto printed = [&e]
        {
            return e->live()->feed()->text().trimmed();
        };

        int ran = 0;

        for (const Probe& p : kProbes)
        {
            if (std::find(cfg.scripts.interpreters.begin(), cfg.scripts.interpreters.end(), p.id) ==
                cfg.scripts.interpreters.end())
            {
                continue;
            }

            const QByteArray body = QByteArray(p.body) +
                                    QByteArray::fromStdString(fleet::ScriptLanguages::find(p.id)->lineComment) +
                                    " tab\t nbsp\xC2\xA0 caf\xC3\xA9 \xF0\x9F\x98\x80 no newline  ";
            UPDRAFT_COMPARE(e->source()->openText(p.id, body, {}), QString());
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
        { // CRLF is kept too
            const QByteArray body =
                "import hashlib\r\nprint(hashlib.sha256(open(__file__, 'rb').read()).hexdigest())\r\n";
            e->source()->openText("python3", body, {});
            go(body);
            finished();
            UPDRAFT_TRY_COMPARE(printed(), ScriptText::fingerprint(body), 20000);
        }

        // again on the same machine: the same script does not ask, a changed one does
        const QByteArray quick = "echo the-secret-word\n";
        e->source()->openText("sh", quick, {});
        go(quick);
        finished();
        e->source()->openText("sh", quick, {});
        UPDRAFT_TRY(!e->againAsks(), 10000);
        QString before = desk->lastCommand();
        REQUIRE(QuickLook::click(in, "runAgain"));
        REQUIRE(!open(in, "runSheet"));
        UPDRAFT_TRY(desk->lastCommand() != before, 20000);
        finished();
        UPDRAFT_TRY(printed().contains("the-secret-word"), 20000);
        REQUIRE(e->live()->feed()->sealNote().contains("Opened with your key"));
        REQUIRE(!FleetServerTest::bodies(w.server).contains("the-secret-word")); // the server never saw it
        w.look(in, "editor-6-output");
        e->setTab(ScriptEditorDesk::Results);
        w.look(in, "editor-7-results");
        e->source()->openText("sh", "echo changed; sleep 60\n", {});
        REQUIRE(e->againAsks());
        before = desk->lastCommand();
        REQUIRE(QuickLook::click(in, "runAgain"));
        UPDRAFT_TRY(open(in, "runSheet"), 5000);
        REQUIRE(QuickLook::click(in, "yes"));
        UPDRAFT_TRY(desk->lastCommand() != before, 20000);
        // and Stop ends it: its own signed command, asked for in this window
        UPDRAFT_TRY(printed().contains("changed"), 20000);
        UPDRAFT_TRY(QuickLook::enabled(in, "stop"), 20000);
        // another tab sends one meanwhile: Stop and Run again are still about what each tab ran itself
        EditorTabs* tabs = w.made->editor()->tabs();
        const QString running = e->live()->command();
        tabs->startNew();
        ScriptEditorDesk* second = editor(w);
        REQUIRE(
            (second != e && !second->ran() && !second->whyNotAgain().isEmpty() && !second->whyNotStopAll().isEmpty()));
        second->source()->openText("sh", "echo second\n", {});
        second->choose({ me });
        go("echo second\n");
        REQUIRE((second->live()->command() == desk->lastCommand() && e->live()->command() == running));
        w.look(in, "editor-8-tabs");
        REQUIRE(QuickLook::click(in, "tab0"));
        UPDRAFT_COMPARE(editor(w), e);
        UPDRAFT_TRY(QuickLook::enabled(in, "stop"), 20000);
        REQUIRE(QuickLook::click(in, "stop"));
        UPDRAFT_TRY(open(in, "approveSheet"), 5000);
        REQUIRE(!open(w.w(), "approveSheet"));
        REQUIRE(w.desk()->approving()->summary().startsWith("Stop the script (" + running + ")"));
        REQUIRE(QuickLook::click(in, "yes"));
        UPDRAFT_TRY(e->live()->results().first()["final"].toBool(), 30000);
        UPDRAFT_COMPARE(e->live()->results().first()["code"].toString(), QString("cancelled"));

        // the history has the same text, and opens it here with its label
        ScriptsDesk* past = w.desk()->scripts();
        w.desk()->setPlace(ConsoleDesk::Scripts);
        UPDRAFT_TRY(!past->script().isEmpty(), 20000);
        past->choose(running + "/" + me); // the newest may be the other tab's
        UPDRAFT_TRY(past->script().contains("changed"), 20000);
        past->edit();
        UPDRAFT_TRY(editor(w) != e, 5000); // beside what was open
        e = editor(w);
        REQUIRE(e->target()->target().isEmpty()); // nobody is chosen in a new tab
        e->choose({ me });
        UPDRAFT_TRY(e->source()->origin().contains("Approved by this console"), 5000);
        UPDRAFT_COMPARE(e->source()->body(), QByteArray("echo changed; sleep 60\n"));
        typed(w, "x");
        REQUIRE(e->source()->origin().endsWith("Edited since."));

        if (!fleet::ScriptLanguages::locate("osascript", os).empty())
        { // a language the owner has not allowed is refused, and it says so
            e->source()->openText("osascript", "return 1\n", {});
            go("return 1\n");
            finished();
            UPDRAFT_COMPARE(e->board()->report().rows[0].stateText(),
                            std::string("Refused (this language is off there)"));
        }

        e->source()->openText("sh", "echo no\n", {}); // stop at the question: nothing is sent
        before = desk->lastCommand();
        e->run();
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
