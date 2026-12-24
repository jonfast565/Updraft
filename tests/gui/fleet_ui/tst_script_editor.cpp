// The script editor (offscreen): text that comes back byte for byte, editing, files and recovery, the rules for asking
// before a run, and whole runs through a real fleet server and a real agent.
#include "../support/GuiTestNetwork.h"
#include "../../agent/AgentFixture.h"
#include "FleetServer.h"
#include "../support/FleetServerTest.h"
#include "../support/Snap.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/fleet_ui/ResultText.h"
#include "updraft/fleet_ui/RolloutPlanDialog.h"
#include "updraft/fleet_ui/SignedScripts.h"
#include "updraft/qt_convert/QtJson.h"

#include <QJsonDocument>
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QApplication>
#include <QCompleter>
#include <QElapsedTimer>
#include <QHeaderView>
#include <QMenu>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTextBlock>
#include "Test.h"
#include <QTest>
#include "QtTestUtil.h"
#include "ThisComputer.h"
#include "Vouching.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using Eol = ScriptText::Eol;
using Answer = ScriptDesk::Confirmation::Answer;

namespace {

QPalette darkPalette()
{
    QPalette p;
    p.setColor(QPalette::Window, QColor(0x1e, 0x1e, 0x1e));
    p.setColor(QPalette::WindowText, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Base, QColor(0x19, 0x19, 0x19));
    p.setColor(QPalette::AlternateBase, QColor(0x22, 0x22, 0x22));
    p.setColor(QPalette::Text, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Button, QColor(0x2a, 0x2a, 0x2a));
    p.setColor(QPalette::ButtonText, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Highlight, QColor(0x33, 0x8c, 0xed));
    p.setColor(QPalette::PlaceholderText, QColor(0x9c, 0x9c, 0x9c));
    return p;
}

QJsonObject machine(const QString &id, const QString &label, const QString &platform, const QString &presence = "Online", const QStringList &groups = {})
{
    return {{"id", id}, {"label", label}, {"platform", platform}, {"presence", presence}, {"host_groups", QJsonArray::fromStringList(groups)}};
}
QString id(int n) { return QStringLiteral("%1").arg(n, 16, 16, QLatin1Char('0')); }
QJsonArray fleetOf(int n)
{
    QJsonArray a;
    for (int i = 0; i < n; ++i) a << machine(id(i), QStringLiteral("web%1").arg(i, 2, 10, QLatin1Char('0')), i % 5 == 4 ? "windows-x64" : "linux-x64", i % 7 == 3 ? "Offline" : "Online", {i % 2 ? "odd" : "even"});
    return a;
}
ScriptRunRequest request(const std::string &interpreter, const std::string &body, const PushTarget &t)
{
    ScriptRunRequest r;
    r.script.interpreter = interpreter;
    r.script.body = body;
    r.target = t;
    return r;
}

// Prints the SHA-256 of its own file: the script's proof of which bytes ran.
struct Probe { const char *id, *body; };
const Probe kProbes[] = {
    {"sh", "{ shasum -a 256 \"$0\" 2>/dev/null || sha256sum \"$0\"; } | cut -c1-64\n"},
    {"bash", "{ shasum -a 256 \"$0\" 2>/dev/null || sha256sum \"$0\"; } | cut -c1-64\n"},
    {"zsh", "{ shasum -a 256 \"$0\" 2>/dev/null || sha256sum \"$0\"; } | cut -c1-64\n"},
    {"pwsh", "(Get-FileHash -Algorithm SHA256 $PSCommandPath).Hash.ToLower()\n"},
    {"python3", "import hashlib\nprint(hashlib.sha256(open(__file__, 'rb').read()).hexdigest())\n"},
    {"perl", "use Digest::SHA;\nprint Digest::SHA->new(256)->addfile($0, 'b')->hexdigest, \"\\n\";\n"},
    {"ruby", "require 'digest'\nputs Digest::SHA256.file(__FILE__).hexdigest\n"},
    {"node", "console.log(require('crypto').createHash('sha256').update(require('fs').readFileSync(__filename)).digest('hex'))\n"},
};

} // namespace

class TstScriptEditor {
public:
    void bytesComeBackExactly()
    {
        const QList<QByteArray> same{"", "x", "a\nb\n", "a\r\nb\r\n", "a\r\nb", "\n\n", "tab\there  \n", "nbsp\xC2\xA0 and \xE2\x80\xA8 sep", "caf\xC3\xA9 \xF0\x9F\x98\x80", "\xE2\x80\xAE rtl \xE2\x80\x8B", "\x01\x1b[0m\x7f"};
        for (const QByteArray &b : same) {
            const auto l = ScriptText::load(b, Eol::Lf);
            REQUIRE_MESSAGE(l.error.isEmpty(), b.toHex().toStdString());
            REQUIRE(l.note.isEmpty());
            ScriptEditorWindow w({});
            UPDRAFT_COMPARE(w.openText("sh", b, {}), QString());
            REQUIRE_MESSAGE(w.body() == b, (b.toHex() + " " + w.body().toHex()).toStdString());   // through the real widget
        }
        const auto mixed = ScriptText::load("a\r\nb\nc\n", Eol::Lf);
        REQUIRE(mixed.note.contains("LF"));
        REQUIRE(mixed.eol == Eol::Lf);
        REQUIRE(!ScriptText::load("a\rb", Eol::Lf).note.isEmpty());
        REQUIRE(ScriptText::load("\xEF\xBB\xBFx", Eol::Lf).bom);
        UPDRAFT_COMPARE(ScriptText::load("\xEF\xBB\xBFx", Eol::Lf).text, QString("x"));
        REQUIRE(ScriptText::load("", Eol::Crlf).eol == Eol::Crlf);
        for (const QByteArray &bad : {QByteArray("\xFF\xFE" "a\0", 4), QByteArray("\xC3("), QByteArray("a\0b", 3), QByteArray("a\xE2\x80\xA9" "b"), QByteArray(600 * 1024, 'x')})
            REQUIRE_MESSAGE(!ScriptText::load(bad, Eol::Lf).error.isEmpty(), bad.left(8).toHex().toStdString());
    }

    void editingLines()
    {
        ScriptEdit e;
        e.setInterpreter("bash");
        e.setPlainText("one\n\ntwo\n  three");
        e.selectAll();
        QTest::keyClick(&e, Qt::Key_Tab);
        UPDRAFT_COMPARE(e.toPlainText(), QString("    one\n\n    two\n      three"));
        e.selectAll();
        QTest::keyClick(&e, Qt::Key_Backtab);
        UPDRAFT_COMPARE(e.toPlainText(), QString("one\n\ntwo\n  three"));
        e.selectAll();
        e.toggleComment();
        UPDRAFT_COMPARE(e.toPlainText(), QString("# one\n\n# two\n  # three"));
        e.selectAll();
        e.toggleComment();
        UPDRAFT_COMPARE(e.toPlainText(), QString("one\n\ntwo\n  three"));
        e.undo();   // a whole toggle is one step
        UPDRAFT_COMPARE(e.toPlainText(), QString("# one\n\n# two\n  # three"));
        e.redo();
        e.goToLine(4);
        UPDRAFT_COMPARE(e.textCursor().blockNumber(), 3);
        e.moveCursor(QTextCursor::EndOfLine);
        QTest::keyClick(&e, Qt::Key_Return, Qt::ShiftModifier);   // never a line separator, and as far in as the line above
        QTest::keyClicks(&e, "x");
        UPDRAFT_COMPARE(ScriptText::bytes(*e.document(), Eol::Lf), QByteArray("one\n\ntwo\n  three\n  x"));
        e.setIndent(4, true);
        e.moveCursor(QTextCursor::End);
        QTest::keyClick(&e, Qt::Key_Tab);
        REQUIRE(e.toPlainText().endsWith("x\t"));
        e.setIndent(4, false);
        e.setPlainText("ab");
        e.moveCursor(QTextCursor::End);
        QTest::keyClick(&e, Qt::Key_Tab);
        UPDRAFT_COMPARE(e.toPlainText(), QString("ab  "));   // to the next stop
        e.setInterpreter("node");
        e.setPlainText("x");
        e.toggleComment();
        UPDRAFT_COMPARE(e.toPlainText(), QString("// x"));
        if (QGuiApplication::platformName() != "offscreen") REQUIRE(QFontInfo(e.font()).fixedPitch());   // offscreen has no such font
        const qreal size = e.font().pointSizeF();
        e.zoomIn(3);
        REQUIRE(e.font().pointSizeF() > size);
        e.resetZoom();
        UPDRAFT_COMPARE(e.font().pointSizeF(), size);
        const int narrow = e.gutterWidth();
        e.setPlainText(QString(20000, u'\n'));
        REQUIRE(e.gutterWidth() > narrow);
    }

    void bracketsMatchOutsideStrings()
    {
        ScriptEdit e;
        e.setInterpreter("bash");
        const QString text = "f() { echo \"}\" $(date) # }\n}";
        e.setPlainText(text);
        UPDRAFT_COMPARE(e.matchingBracket(int(text.indexOf('{'))), int(text.size()) - 1);
        UPDRAFT_COMPARE(e.matchingBracket(int(text.size()) - 1), int(text.indexOf('{')));
        UPDRAFT_COMPARE(e.matchingBracket(int(text.indexOf('"')) + 1), -1);   // the one in the string
        UPDRAFT_COMPARE(e.matchingBracket(0), -1);
        e.setPlainText("(((");
        UPDRAFT_COMPARE(e.matchingBracket(0), -1);
        QTextCursor c = e.textCursor();
        e.setPlainText("(a)");
        c.setPosition(3);
        e.setTextCursor(c);
        UPDRAFT_COMPARE(e.extraSelections().size(), qsizetype(3));   // the line and both brackets
    }

    void findAndReplace()
    {
        ScriptEditorWindow w({});
        w.show();
        w.openText("sh", "Foo foo\nbar foo\n", {});
        ScriptFindBar *f = w.findBar();
        f->open(true);
        REQUIRE(f->isVisible());
        f->findEdit()->clear();
        QTest::keyClicks(f->findEdit(), "foo");
        UPDRAFT_COMPARE(w.edit()->textCursor().selectionStart(), 0);
        UPDRAFT_COMPARE(f->status()->text(), QString("3 found"));
        QTest::keyClick(f->findEdit(), Qt::Key_Return);
        UPDRAFT_COMPARE(w.edit()->textCursor().selectionStart(), 4);
        f->caseBox()->setChecked(true);
        f->nextButton()->click();
        f->nextButton()->click();   // round to the first lower-case one
        UPDRAFT_COMPARE(w.edit()->textCursor().selectionStart(), 4);
        f->previousButton()->click();
        UPDRAFT_COMPARE(w.edit()->textCursor().selectionStart(), 12);
        f->replaceEdit()->setText("x");
        f->replaceButton()->click();
        UPDRAFT_COMPARE(w.edit()->toPlainText(), QString("Foo foo\nbar x\n"));
        f->caseBox()->setChecked(false);
        f->findEdit()->setText("foo");
        f->replaceEdit()->setText("foofoo");   // what it puts in is not searched again
        f->replaceAllButton()->click();
        UPDRAFT_COMPARE(w.edit()->toPlainText(), QString("foofoo foofoo\nbar x\n"));
        UPDRAFT_COMPARE(f->status()->text(), QString("2 replaced"));
        w.edit()->undo();
        UPDRAFT_COMPARE(w.edit()->toPlainText(), QString("Foo foo\nbar x\n"));
        f->findEdit()->setText("nothing");
        f->nextButton()->click();
        UPDRAFT_COMPARE(f->status()->text(), QString("Not found"));
        QTest::keyClick(f->findEdit(), Qt::Key_Escape);
        REQUIRE(!f->isVisible());
    }

    void filesKeepTheirBytesAndLanguage()
    {
        QTemporaryDir dir;
        ScriptEditorWindow w(dir.filePath("store"));
        UPDRAFT_COMPARE(w.interpreter(), QString("bash"));
        const QByteArray bytes = "\xEF\xBB\xBFWrite-Output 1\r\nWrite-Output \xC2\xA0 2";
        REQUIRE(updraft::test::writeFile(dir.filePath("a.ps1"), bytes));
        UPDRAFT_COMPARE(w.openFile(dir.filePath("a.ps1")), QString());
        UPDRAFT_COMPARE(w.interpreter(), QString("powershell"));
        REQUIRE(w.eol() == Eol::Crlf);
        REQUIRE(w.origin()->text().contains("byte order mark"));
        REQUIRE(!w.edit()->document()->isModified());
        UPDRAFT_COMPARE(w.body(), bytes.mid(3));           // what is signed
        REQUIRE(w.saveTo(dir.filePath("b.ps1")));
        UPDRAFT_COMPARE(updraft::test::readAll(dir.filePath("b.ps1")), bytes);   // what is saved
        REQUIRE(updraft::test::writeFile(dir.filePath("c.sh"), "#!/usr/bin/perl\nprint 1;\n"));
        UPDRAFT_COMPARE(w.openFile(dir.filePath("c.sh")), QString());
        UPDRAFT_COMPARE(w.interpreter(), QString("perl"));   // the first line wins
        w.setInterpreter("ruby");                           // and a person over both
        UPDRAFT_COMPARE(w.interpreter(), QString("ruby"));
        REQUIRE(updraft::test::writeFile(dir.filePath("mixed.sh"), "a\r\nb\nc\n"));
        w.openFile(dir.filePath("mixed.sh"));
        REQUIRE(w.edit()->document()->isModified());       // it is no longer the file's text, and says so
        REQUIRE(w.origin()->text().contains("different ways"));
        REQUIRE(updraft::test::writeFile(dir.filePath("bad.sh"), QByteArray("\xFF\xFE" "a\0", 4)));
        REQUIRE(w.openFile(dir.filePath("bad.sh")).contains("UTF-16"));
        REQUIRE(!w.openFile(dir.filePath("none.sh")).isEmpty());
        UPDRAFT_COMPARE(w.drafts().recent(), (QStringList{dir.filePath("mixed.sh"), dir.filePath("c.sh"), dir.filePath("b.ps1"), dir.filePath("a.ps1")}));
        w.newScript("cmd", "@echo off\r\n");
        REQUIRE(w.eol() == Eol::Crlf);
        UPDRAFT_COMPARE(w.body(), QByteArray("@echo off\r\n"));
        w.newScript("cmd");
        REQUIRE(w.eol() == Eol::Crlf);                      // a new batch file gets CRLF
        w.newScript("sh");
        REQUIRE(w.eol() == Eol::Lf);
    }

    void unsavedTextIsAskedAboutAndSurvivesACrash()
    {
        QTemporaryDir dir;
        const QString store = dir.filePath("store");
        const auto drafts = [&] { return QDir(store).entryList({"*.draft"}); };
        int asked = 0;
        auto answer = ScriptEditorWindow::Unsaved::Cancel;
        {
            ScriptEditorWindow w(store);
            w.setAskUnsaved([&] { ++asked; return answer; });
            REQUIRE(w.mayReplace());                        // nothing typed yet
            UPDRAFT_COMPARE(asked, 0);
            w.show();
            w.newScript("python3");
            w.edit()->insertPlainText("token = 'abc'\xC2\xA0\n");
            w.edit()->insertPlainText(QString(QChar(0xA0)));
            REQUIRE(!w.mayReplace());
            UPDRAFT_COMPARE(asked, 1);
            UPDRAFT_TRY_COMPARE(drafts().size(), qsizetype(1), 10000);
            const QString draft = store + "/" + drafts().first();
#ifndef Q_OS_WIN
            UPDRAFT_COMPARE(int(QFile::permissions(draft) & 0x0077), 0);   // the owner's alone
            UPDRAFT_COMPARE(int(QFile::permissions(store) & 0x0077), 0);
#endif
            REQUIRE(!w.close());                            // Cancel keeps it open
            {   // another console leaves a draft alone whose editor is open
                ScriptDrafts other(store);
                REQUIRE(!other.recover().has_value());
            }
            // the crash: the draft is left behind by an editor that is gone
            REQUIRE(QFile::copy(draft, dir.filePath("kept")));
            answer = ScriptEditorWindow::Unsaved::Discard;
            REQUIRE(w.close());
            UPDRAFT_COMPARE(drafts().size(), qsizetype(0));   // thrown away on purpose: gone
            REQUIRE(QFile::copy(dir.filePath("kept"), store + "/dead.draft"));
        }
        {
            ScriptEditorWindow w(store);
            UPDRAFT_COMPARE(w.interpreter(), QString("python3"));
            REQUIRE(w.body().startsWith("token = 'abc'"));
            REQUIRE(w.body().endsWith("\xC2\xA0"));
            REQUIRE(w.edit()->document()->isModified());
            REQUIRE(w.origin()->text().contains("Recovered"));
            REQUIRE(w.saveTo(dir.filePath("saved.py")));
            UPDRAFT_COMPARE(drafts().size(), qsizetype(0));   // saved: no copy stays behind
        }
        REQUIRE(updraft::test::writeFile(store + "/junk.draft", "not a draft"));
        ScriptEditorWindow w(store);
        REQUIRE(w.body().isEmpty());
        UPDRAFT_COMPARE(drafts().size(), qsizetype(0));
    }

    void warningsAndTheSizeAreShown()
    {
        ScriptEditorWindow w({});
        w.targets()->setMachines(fleetOf(10));
        w.openText("zsh", "#!/bin/bash\r\npassword=hunter22\r\n", {});
        w.targets()->choose({id(0), id(4)});
        const auto has = [&](const QString &text) { return !w.warningList()->findItems(text, Qt::MatchContains).isEmpty(); };
        UPDRAFT_TRY(has("names bash"), 5000);
        REQUIRE(has("password or token"));
        REQUIRE(has("Windows can't run Zsh"));
        REQUIRE(has("CRLF"));
        UPDRAFT_COMPARE(w.bottom()->tabText(0), QString("Warnings (4)"));
        REQUIRE(w.runButton()->isEnabled());                // advice only
        REQUIRE(w.fullness() < 5);
        w.openText("sh", QByteArray(48 * 1024, 'x'), {});
        UPDRAFT_COMPARE(w.fullness(), 100);
        REQUIRE(w.runButton()->isEnabled());
        w.openText("sh", QByteArray(48 * 1024 + 1, 'x'), {});
        REQUIRE(w.fullness() > 100);
        REQUIRE(!w.runButton()->isEnabled());
        w.openText("sh", QByteArray(40 * 1024, '"'), {});    // fits as text, not once written as JSON
        REQUIRE(w.fullness() > 100);
        REQUIRE(!w.runButton()->isEnabled());
        REQUIRE(w.sizeLabel()->text().startsWith("40.0 of 48 KiB"));
        w.openText("sh", "if true; then\n", {});
        w.checkSyntax();
        UPDRAFT_TRY(w.syntaxLabel()->text() != "Checking…", 20000);
        MESSAGE(w.syntaxLabel()->text().toStdString());
        w.openText("perl", "BEGIN { die }", {});
        w.checkSyntax();
        UPDRAFT_TRY(w.syntaxLabel()->text().startsWith("Not checked."), 20000);
        REQUIRE(w.runButton()->text() == "Run…");
    }

    void theLimitSizeStaysQuickToEdit()
    {
        ScriptEditorWindow w({});
        w.show();
        QByteArray body;
        while (body.size() < 47 * 1024) body += "if [ \"$x\" = 'y' ]; then echo ${x} | grep -v \"a b\"; fi # note\n";
        QElapsedTimer t;
        t.start();
        w.openText("bash", body, {});
        for (int i = 0; i < 20; ++i) QTest::keyClicks(w.edit(), "x");
        w.openText("perl", QByteArray(47 * 1024, '/'), {});   // one long line
        QTest::keyClicks(w.edit(), "s{(");
        QCoreApplication::processEvents();
        REQUIRE_MESSAGE(t.elapsed() < 15000, t.elapsed());
    }

    void whoARunReaches()
    {
        const QJsonArray fleet = fleetOf(10);   // 3 is offline, 4 and 9 run Windows
        PushTarget all, odd, two;
        all.all = true;
        odd.groups = {"odd"};
        two.machines = {id(0).toStdString(), id(4).toStdString()};
        ScriptReach r = ScriptReach::of(fleet, all, "bash");
        UPDRAFT_COMPARE(r.run.size(), qsizetype(7));
        UPDRAFT_COMPARE(r.offline, QStringList{"web03"});
        UPDRAFT_COMPARE(r.cannot, (QStringList{"web04", "web09"}));
        UPDRAFT_COMPARE(r.text("Bash"), QString("7 machines will run it · 1 offline (only if back in time) · 2 can't run Bash and will refuse"));
        UPDRAFT_COMPARE(ScriptReach::of(fleet, all, "cmd").run.size(), qsizetype(2));
        UPDRAFT_COMPARE(ScriptReach::of(fleet, odd, "node").machines(), 5);
        UPDRAFT_COMPARE(ScriptReach::of(fleet, two, "sh").cannot, QStringList{"web04"});
        UPDRAFT_COMPARE(ScriptReach::of(fleet, {}, "sh").text("x"), QString("No machines this console knows."));

        ScriptTargetPanel p;
        p.setMachines(fleet);
        REQUIRE(p.target().isEmpty());
        p.search()->setText("windows");
        int shown = 0;
        for (int i = 0; i < p.machineList()->count(); ++i) shown += !p.machineList()->item(i)->isHidden();
        UPDRAFT_COMPARE(shown, 2);
        p.setConsoleSelection({id(1), id(2)});
        p.selectionButton()->click();
        UPDRAFT_COMPARE(p.target().machines.size(), std::size_t(2));
        p.setMachines(fleet);                                // a poll keeps the choice
        UPDRAFT_COMPARE(p.target().machines.size(), std::size_t(2));
        p.groupsRadio()->setChecked(true);
        REQUIRE(p.target().isEmpty());
        p.groupList()->item(0)->setCheckState(Qt::Checked);
        UPDRAFT_COMPARE(p.target().groups, std::vector<std::string>{"even"});
        p.everyoneRadio()->setChecked(true);
        REQUIRE(p.target().all);
        // arguments and checks there and back
        fleet::Script s, back;
        s.args = {"--role", "two words"};
        s.checks = {{"up", fleet::ScriptCheck::Kind::Program, "/bin/test", {"-d", "/a b"}}, {"ok", fleet::ScriptCheck::Kind::ExitCode, "0", {}}};
        s.timeoutSec = 600;
        p.setLimits(s);
        QString why;
        REQUIRE(p.limits(&back, &why));
        UPDRAFT_COMPARE(back.args, s.args);
        UPDRAFT_COMPARE(back.checks.size(), std::size_t(2));
        UPDRAFT_COMPARE(back.checks[0].args, s.checks[0].args);
        UPDRAFT_COMPARE(back.timeoutSec, 600);
        p.checksEdit()->setPlainText("nonsense");
        REQUIRE(!p.limits(&back, &why));
    }

    void theConfirmationRules()
    {
        const QJsonArray fleet = fleetOf(25);
        PushTarget one, twenty, more, all;
        one.machines = {id(0).toStdString()};
        for (int i = 0; i < 21; ++i) { if (i < 20) twenty.machines.push_back(id(i).toStdString()); more.machines.push_back(id(i).toStdString()); }
        all.all = true;
        REQUIRE(!RunRules::needsNumber(one, 1));
        REQUIRE(!RunRules::needsNumber(twenty, 20));
        REQUIRE(RunRules::needsNumber(more, 21));
        REQUIRE(RunRules::needsNumber(all, 1));              // everyone, however few that is today

        const auto make = [&](const PushTarget &t) {
            ScriptRunRequest r = request("pwsh", "Write-Output 1\n", t);
            r.name = "<b>fix</b>.ps1";
            r.script.args = {"a b"};
            return std::make_unique<ScriptRunDialog>(r, ScriptReach::of(fleet, t, "pwsh"), fleet::ScriptLint::check("pwsh", "password=hunter22"), "/keys/me", true);
        };
        auto d = make(one);
        REQUIRE(d->runButton()->isEnabled());
        REQUIRE(d->numberEdit()->isHidden());
        for (const QString &say : {"<b>fix</b>.ps1", "15 bytes, 1 line, lines end in LF", "PowerShell 7", "byte order mark", "[a b]", "web00", "1 machine will run it"})
            REQUIRE_MESSAGE(d->summary()->text().contains(say), (say + " in " + d->summary()->text()).toStdString());
        UPDRAFT_COMPARE(d->summary()->textFormat(), Qt::PlainText);
        UPDRAFT_COMPARE(d->fingerprint()->text().remove('\n'), ScriptText::fingerprint("Write-Output 1\n"));
        REQUIRE(d->warnings()->text().contains("password or token"));
        d->keyEdit()->clear();
        REQUIRE(!d->runButton()->isEnabled());
        d = make(all);
        REQUIRE(!d->numberEdit()->isHidden());
        REQUIRE(!d->runButton()->isEnabled());
        d->numberEdit()->setText("24");
        REQUIRE(!d->runButton()->isEnabled());
        d->numberEdit()->setText("25");
        REQUIRE(d->runButton()->isEnabled());
        REQUIRE(d->summary()->text().contains("On: every machine"));
        {   // everyone, while the console knows nobody yet: still a number to type
            ScriptRunDialog none(request("sh", "x", all), ScriptReach::of({}, all, "sh"), {}, "/keys/me", true);
            REQUIRE(!none.runButton()->isEnabled());
            none.numberEdit()->setText("0");
            REQUIRE(none.runButton()->isEnabled());
        }
        d->stageButton()->click();
        UPDRAFT_COMPARE(d->result(), ScriptRunDialog::kStage);

        // running again without asking: one machine, the very same script, and it did run there
        ScriptRuns runs;
        const ScriptRunRequest r = request("sh", "echo 1\n", one);
        const auto answer = [](const QString &m, const char *outcome, const char *code) { return QJsonArray{QJsonObject{{"machine", m}, {"outcome", outcome}, {"code", code}}}; };
        REQUIRE(!runs.mayRunAgain(r));
        runs.sent("cmd-1", r);
        REQUIRE(!runs.mayRunAgain(r));                       // sent is not run
        runs.results("cmd-1", answer(id(0), "refused", "scripts-off"));
        REQUIRE(!runs.mayRunAgain(r));
        runs.results("cmd-9", answer(id(0), "applied", "started"));
        REQUIRE(!runs.mayRunAgain(r));
        runs.results("cmd-1", answer(id(0), "applied", "started"));
        REQUIRE(runs.mayRunAgain(r));
        ScriptRunRequest other = r;
        other.script.body = "echo 2\n";
        REQUIRE(!runs.mayRunAgain(other));
        other = r;
        other.script.args = {"x"};
        REQUIRE(!runs.mayRunAgain(other));
        other = r;
        other.target = twenty;
        REQUIRE(!runs.mayRunAgain(other));
        other = r;
        other.target.machines = {id(1).toStdString()};
        REQUIRE(!runs.mayRunAgain(other));
        other = r;
        other.target = all;
        REQUIRE(!runs.mayRunAgain(other));
    }

    // The whole way: typed here, signed, relayed by a real server, verified and run by a real agent, and its output back.
    void whatIsOnScreenIsWhatRuns()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.http.maxRequest = 256 * 1024;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QString url = QStringLiteral("http://127.0.0.1:%1").arg(server.port());

        Fixture f;
        std::string why;
        f.fleet.account(f.publisher.id()).may.emplace_back(Right::kEnrol);
        REQUIRE(f.init());
        const test::ThisComputer here(f.fleet);
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.report.url = url.toStdString() + "/v1/report";
        ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
        cfg.report.telemetry = true;
        cfg.report.commands = true;
        cfg.scripts.enabled = true;
        const std::string os = base::Platform::osName(base::Platform::currentOs());
        for (const Probe &p : kProbes) if (!fleet::ScriptLanguages::locate(p.id, os).empty()) cfg.scripts.interpreters.push_back(p.id);
        if (os == "windows" && !fleet::ScriptLanguages::locate("powershell", os).empty()) cfg.scripts.interpreters.push_back("powershell");   // stands in for sh below
        TestEngine agent(cfg);
        REQUIRE_MESSAGE(agent.start(&why), why);
        REQUIRE(runUntilIdle(agent));
        ::updraft::test::Vouching::by(f.fleet, f.publisher, server, Fixture::machineHash(cfg));
        QTimer asks;                                         // the agent asks for commands at each check
        QObject::connect(&asks, &QTimer::timeout, [&] { agent.checkNow(); });
        asks.start(250);

        QTemporaryFile keyFile;
        REQUIRE(keyFile.open());
        keyFile.write(QByteArray::fromStdString(base::Crypto::toBase64(f.keys.secretKey)));
        keyFile.flush();
        QtFleetClient client;
        ConsoleWindow console(&client);
        console.show();
        REQUIRE(client.setServer(QUrl(url), "admin").isEmpty());
        UPDRAFT_TRY((client.refresh(), client.machines().size() == 1), 20000);
        const QString me = client.machines().first().toObject().value("id").toString();

        ScriptDesk *desk = console.scriptDesk();
        QStringList fingerprints;
        int confirmed = 0;
        desk->setConfirm([&](const ScriptRunRequest &r, const ScriptReach &reach, const std::vector<fleet::ScriptWarning> &) {
            ++confirmed;
            UPDRAFT_COMPARE(reach.run.size(), qsizetype(1));
            ScriptRunDialog dlg(r, reach, {}, keyFile.fileName(), true);
            dlg.setPrivate(console.privateScripts());
            UPDRAFT_TRY(dlg.runButton()->isEnabled(), 10000);   // once the list with the vouch is here
            fingerprints << dlg.fingerprint()->text().remove('\n');
            desk->window()->edit()->insertPlainText("typed while asking");   // must not reach the machine
            desk->window()->edit()->undo();
            return ScriptDesk::Confirmation{Answer::Run, keys::KeyRef::file(keyFile.fileName().toStdString())};
        });
        desk->open({me});
        ScriptEditorWindow *w = desk->window();
        REQUIRE(w->isVisible());
        const auto finish = [&](const QString &before) {
            UPDRAFT_TRY(desk->lastCommand() != before, 20000);
            UPDRAFT_TRY(w->live()->machines().size() == 1 && w->live()->machines().first().toObject().value("final").toBool(), 60000);
            UPDRAFT_TRY(w->results()->report().rows.size() == 1 && w->results()->report().complete() && !w->results()->working(), 30000);
        };
        int ran = 0;
        for (const Probe &p : kProbes) {
            if (std::find(cfg.scripts.interpreters.begin(), cfg.scripts.interpreters.end(), p.id) == cfg.scripts.interpreters.end()) continue;
            const auto *language = fleet::ScriptLanguages::find(p.id);
            const QByteArray body = QByteArray(p.body) + QByteArray::fromStdString(language->lineComment) + " tab\t nbsp\xC2\xA0 caf\xC3\xA9 \xF0\x9F\x98\x80 no newline  ";
            UPDRAFT_COMPARE(w->openText(p.id, body, {}), QString());
            w->targets()->choose({me});
            const QString before = desk->lastCommand();
            w->runButton()->click();
            finish(before);
            UPDRAFT_COMPARE(fingerprints.last(), ScriptText::fingerprint(body));
            const QString printed = w->live()->output()->toPlainText().trimmed();
            const QByteArray file = QByteArray::fromStdString(fleet::ScriptLanguages::fileBytes(p.id, body.toStdString()));   // with the mark the table announces
            REQUIRE_MESSAGE(printed == ScriptText::fingerprint(file), (QString(p.id) + ": " + printed).toStdString());
            ++ran;
        }
        MESSAGE("languages run end to end: " << ran);
        REQUIRE(ran > 0);
        // CRLF is kept too: a language that takes it
        if (!fleet::ScriptLanguages::locate("python3", os).empty()) {
            const QByteArray body = "import hashlib\r\nprint(hashlib.sha256(open(__file__, 'rb').read()).hexdigest())\r\n";
            w->openText("python3", body, {});
            REQUIRE(w->eol() == Eol::Crlf);
            const QString before = desk->lastCommand();
            w->runButton()->click();
            finish(before);
            UPDRAFT_COMPARE(w->live()->output()->toPlainText().trimmed(), ScriptText::fingerprint(body));
        }

        // again on the same machine: the same script does not ask, a changed one does
        UPDRAFT_TRY(w->runAgainButton()->isEnabled(), 10000);
        int asked = confirmed;
        QString before = desk->lastCommand();
        w->runAgainButton()->click();
        finish(before);
        UPDRAFT_COMPARE(confirmed, asked);
        const bool windows = os == "windows";
        w->openText(windows ? "powershell" : "sh", windows ? "Write-Output changed; Start-Sleep 60\n" : "echo changed; sleep 60\n", {});
        before = desk->lastCommand();
        w->runAgainButton()->click();
        UPDRAFT_COMPARE(confirmed, asked + 1);
        UPDRAFT_TRY(desk->lastCommand() != before, 20000);
        // and Stop ends it: its own signed command
        console.setKeyPrompt([&](const QString &summary, const QString &) { REQUIRE(summary.startsWith("Stop the script")); return keyFile.fileName(); });
        REQUIRE_MESSAGE(::updraft::test::Wait::waitFor([&] { return w->stopButton()->isEnabled(); }, 20000), QJsonDocument(w->live()->machines()).toJson().toStdString());
        UPDRAFT_TRY(w->live()->output()->toPlainText().contains("changed"), 20000);
        updraft::test::snap(w, "fleet-42-script-editor-live-light");
        w->stopButton()->click();
        UPDRAFT_TRY(ResultText::outcome(w->live()->machines().first().toObject()) == "Failed (cancelled)", 30000);

        // Script history has the same fingerprint, and opens it in the editor with its label
        console.showPage(ConsoleWindow::ScriptsIdx);
        JobsView *jobs = console.scripts()->view();
        UPDRAFT_TRY(jobs->table()->rowCount() > 0 && !jobs->shownBody().isEmpty(), 20000);
        REQUIRE(jobs->meta()->text().contains(ScriptText::fingerprint(jobs->shownBody())));
        const QByteArray body = jobs->shownBody();
        w->openText("sh", "", {});
        jobs->editButton()->click();
        UPDRAFT_COMPARE(w->body(), body);
        REQUIRE_MESSAGE(w->origin()->text().contains("Signed by this console"), w->origin()->text().toStdString());
        w->edit()->insertPlainText("x");
        UPDRAFT_TRY(w->origin()->text().endsWith("Edited since."), 5000);
        w->edit()->undo();
        w->edit()->document()->setModified(false);

        // a language the owner has not allowed is refused, and the console says so
        if (!fleet::ScriptLanguages::locate("osascript", os).empty()) {
            w->openText("osascript", "return 1\n", {});
            before = desk->lastCommand();
            w->runButton()->click();
            finish(before);
            UPDRAFT_COMPARE(w->results()->report().rows[0].stateText(), std::string("Refused (interpreter)"));
        }
        // stop at the confirmation: nothing is sent
        desk->setConfirm([&](const ScriptRunRequest &, const ScriptReach &, const std::vector<fleet::ScriptWarning> &) { return ScriptDesk::Confirmation{}; });
        w->openText("sh", "echo no\n", {});
        before = desk->lastCommand();
        w->runButton()->click();
        ::updraft::test::Wait::wait(300);
        UPDRAFT_COMPARE(desk->lastCommand(), before);
    }

    // "Stage this instead": the exact script, its checks and arguments go into a plan; nothing is signed.
    void stagingTakesTheExactScript()
    {
        QtFleetClient client;
        REQUIRE(client.setServer(QUrl("http://127.0.0.1:1"), "admin").isEmpty());   // the plan names the server it is judged by
        std::optional<rollout::Plan> staged;
        ScriptDesk::Console c;
        c.send = [](const fleet::Command &, const keys::KeyRef &, bool, PushController::Done) { REQUIRE(false); };
        c.control = [](const fleet::BuiltCommand &, const QString &) {};
        c.lastKey = [] { return keys::KeyRef(); };
        c.rememberKey = [](const keys::KeyRef &) {};
        c.stage = [&](const rollout::Plan &p, const std::function<void()> &saved) { staged = p; saved(); };
        c.notice = [](const QString &, ui_style::Tone) {};
        c.selectedMachines = [] { return QStringList(); };
        ScriptDesk desk(&client, c, {});
        desk.setConfirm([](const ScriptRunRequest &, const ScriptReach &, const std::vector<fleet::ScriptWarning> &) { return ScriptDesk::Confirmation{Answer::Stage, {}, false}; });
        ScriptEditorWindow *w = desk.window();
        w->openText("bash", "echo \xC2\xA0 1", {});
        w->targets()->argsEdit()->setText("a \"b c\"");
        w->targets()->checksEdit()->setPlainText("ok exit-code 0");
        w->targets()->setMachines(fleetOf(3));
        w->targets()->everyoneRadio()->setChecked(true);
        w->runButton()->click();
        REQUIRE(staged);
        UPDRAFT_COMPARE(staged->command->command.script.body, std::string("echo \xC2\xA0 1"));
        UPDRAFT_COMPARE(staged->command->command.script.args, (std::vector<std::string>{"a", "b c"}));
        UPDRAFT_COMPARE(staged->command->command.script.checks.size(), std::size_t(1));
        UPDRAFT_COMPARE(staged->problem(), std::string());
        staged.reset();
        w->stageButton()->click();
        REQUIRE(staged);
        rollout::Inventory inv;
        RolloutPlanDialog dlg(inv, *staged);
        const auto plan = dlg.plan();
        REQUIRE(plan);
        UPDRAFT_COMPARE(plan->command->command.script.body, std::string("echo \xC2\xA0 1"));
    }

    // The arguments and checks are signed too: a server that changes them is caught, and its copy is not taken into the editor.
    void historyDoesNotTrustTheServersArguments()
    {
        fleet::Script mine;
        mine.interpreter = "sh";
        mine.body = "echo 1\n";
        mine.args = {"safe"};
        SignedScripts signedHere;
        signedHere.remember("cmd-1", mine);
        QJsonObject copy{{"interpreter", "sh"}, {"body", "echo 1\n"}, {"timeout_sec", mine.timeoutSec}, {"args", QJsonArray{"safe"}}, {"checks", QJsonArray()}};
        UPDRAFT_COMPARE(ScriptOrigin::of({{"script", copy}}, signedHere.find("cmd-1")), ScriptOrigin::Source::Console);
        copy.insert("checks", QJsonArray{QJsonObject{{"name", "x"}, {"kind", "program"}, {"value", "/bin/evil"}, {"args", QJsonArray{"now"}}}});
        UPDRAFT_COMPARE(ScriptOrigin::of({{"script", copy}}, signedHere.find("cmd-1")), ScriptOrigin::Source::Mismatch);
        JobsView view;
        view.showScript({{"script", copy}}, signedHere.find("cmd-1"));
        UPDRAFT_COMPARE(view.shownScript().args, std::vector<std::string>{"safe"});
        REQUIRE(view.shownScript().checks.empty());
        view.showScript({{"script", copy}}, std::nullopt);
        UPDRAFT_COMPARE(view.source(), ScriptOrigin::Source::Server);
        UPDRAFT_COMPARE(view.shownScript().checks.size(), std::size_t(1));

        QtFleetClient client;
        ScriptDesk::Console c;
        c.lastKey = [] { return keys::KeyRef(); };
        c.notice = [](const QString &, ui_style::Tone) {};
        c.selectedMachines = [] { return QStringList(); };
        ScriptDesk desk(&client, c, {});
        desk.openFromHistory(&view);
        REQUIRE(desk.window()->origin()->text().contains("read them before you run it"));
        REQUIRE(desk.window()->targets()->checksEdit()->toPlainText().contains("/bin/evil"));   // shown, not hidden
    }

    void everythingHasANameAndLooksRight()
    {
        ScriptEditorWindow w({});
        w.targets()->setMachines(fleetOf(14));
        w.setRunAgain("web00");
        w.openText("bash", "#!/bin/bash\n# Free some space on the build machines\nset -euo pipefail\n\nCACHE=\"$HOME/Library/Caches\"\nfor dir in \"$CACHE\"/*; do\n"
                           "  if [ -d \"$dir\" ]; then\n    size=$(du -sk \"$dir\" | cut -f1)\n    echo \"$dir: ${size} KiB\"\n  fi\ndone\n\ncat <<EOF\nif this is text, it is not coloured as code\nEOF\nexit 0\n",
                   "From Script history (cmd-1a2b3c4d5e6f7a8b). Signed by this console: this is the text it signed.");
        w.targets()->choose({id(0), id(1), id(3), id(4)});
        w.edit()->goToLine(7);
        w.edit()->moveCursor(QTextCursor::EndOfLine);
        w.show();
        w.findBar()->open(true);
        const auto check = [](QWidget *top) {
            for (auto *b : top->findChildren<QWidget *>()) {
                const bool control = qobject_cast<QAbstractButton *>(b) || qobject_cast<QComboBox *>(b) || qobject_cast<QLineEdit *>(b) || qobject_cast<QAbstractItemView *>(b) ||
                                     qobject_cast<QPlainTextEdit *>(b) || qobject_cast<QAbstractSpinBox *>(b);
                if (!control || qobject_cast<QHeaderView *>(b) || b->objectName().startsWith("qt_") || qstrcmp(b->metaObject()->className(), "QComboBoxListView") == 0 || qstrcmp(b->metaObject()->className(), "QLineEditIconButton") == 0 || qstrcmp(b->metaObject()->className(), "QTableCornerButton") == 0) continue;
                const auto *button = qobject_cast<QAbstractButton *>(b);
                const QString name = b->accessibleName().isEmpty() && button ? button->text() : b->accessibleName();
                REQUIRE_MESSAGE(!name.trimmed().isEmpty(), (QString(b->metaObject()->className()) + " in " + b->parentWidget()->metaObject()->className()).toStdString());
            }
        };
        check(&w);
        // the keyboard gets out of the text, and everywhere
        w.activateWindow();
        w.edit()->setFocus();
        QTest::keyClick(w.edit(), Qt::Key_F6);
        REQUIRE(w.focusWidget() != w.edit());   // whether or not the window is the active one
        w.findBar()->hide();
        updraft::test::snap(&w, "fleet-40-script-editor-light");
        const QPalette light = qApp->palette();
        PushTarget all;
        all.all = true;
        const ScriptRunRequest r = [&] { ScriptRunRequest x = request("bash", w.body().toStdString(), all); x.name = "free-space.sh"; x.script.args = {"--dry-run"}; return x; }();
        const auto dialog = [&](const QString &name) {
            ScriptRunDialog d(r, ScriptReach::of(fleetOf(14), all, "bash"), fleet::ScriptLint::check("bash", "token=abcdef123456"), "/Users/me/keys/publisher.key", true);
            d.setStyleSheet(ui_style::styleSheet(d.palette()));
            d.show();
            check(&d);
            updraft::test::snap(&d, name);
        };
        dialog("fleet-41-script-confirm-light");
        qApp->setPalette(darkPalette());
        w.findBar()->open(true);
        updraft::test::snap(&w, "fleet-40-script-editor-dark");
        dialog("fleet-41-script-confirm-dark");
        qApp->setPalette(light);
    }

    void completionOffersTheLanguagesWords()
    {
        ScriptEdit e;
        e.show();
        e.setInterpreter("python3");
        e.setPlainText("continuation = 1\ncon");
        e.moveCursor(QTextCursor::End);
        e.complete();
        auto *popup = e.findChild<QCompleter *>()->popup();
        REQUIRE(popup->isVisible());
        QStringList words;
        for (int i = 0; i < popup->model()->rowCount(); ++i) words << popup->model()->index(i, 0).data().toString();
        REQUIRE(words.contains("continue"));
        REQUIRE(words.contains("continuation"));   // from the script itself
        emit e.findChild<QCompleter *>()->activated(QStringLiteral("continue"));
        REQUIRE(e.toPlainText().endsWith("\ncontinue"));
    }
};

UPDRAFT_CASE(TstScriptEditor, bytesComeBackExactly)
UPDRAFT_CASE(TstScriptEditor, editingLines)
UPDRAFT_CASE(TstScriptEditor, bracketsMatchOutsideStrings)
UPDRAFT_CASE(TstScriptEditor, findAndReplace)
UPDRAFT_CASE(TstScriptEditor, completionOffersTheLanguagesWords)
UPDRAFT_CASE(TstScriptEditor, filesKeepTheirBytesAndLanguage)
UPDRAFT_CASE(TstScriptEditor, unsavedTextIsAskedAboutAndSurvivesACrash)
UPDRAFT_CASE(TstScriptEditor, warningsAndTheSizeAreShown)
UPDRAFT_CASE(TstScriptEditor, theLimitSizeStaysQuickToEdit)
UPDRAFT_CASE(TstScriptEditor, whoARunReaches)
UPDRAFT_CASE(TstScriptEditor, theConfirmationRules)
UPDRAFT_CASE(TstScriptEditor, stagingTakesTheExactScript)
UPDRAFT_CASE(TstScriptEditor, whatIsOnScreenIsWhatRuns)
UPDRAFT_CASE(TstScriptEditor, historyDoesNotTrustTheServersArguments)
UPDRAFT_CASE(TstScriptEditor, everythingHasANameAndLooksRight)
