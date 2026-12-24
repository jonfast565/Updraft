// The script IDE without its window: the script and its forms stay one text, every property is judged while it is typed, files
// are never lost without a question, and a build makes a package that loads, replaces nothing unasked and can be stopped.
#include "../support/QtTestUtil.h"
#include "IdeScripts.h"
#include "Test.h"

#include "updraft/base/Platform.h"
#include "updraft/ide_ui/IdeDesk.h"
#include "updraft/ide_ui/UdsLanguage.h"
#include "updraft/setup/SetupSession.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>

using namespace updraft;
using ide_ui::FieldForm;
using ide_ui::FileAsk;
using ide_ui::IdeDesk;
using ide_ui::UdsLanguage;
using Kind = code_edit::ScriptToken;
using test::kForm;
using test::readAll;
using test::writeFile;

namespace {

struct Bench {
    QTemporaryDir dir;
    QSettings settings{dir.filePath("s.ini"), QSettings::IniFormat};
    IdeDesk d{&settings};
    QString chosen;                                    // what the person picks in a dialog
    int dialogs = 0;
    explicit Bench(const char *script = kForm)
    {
        d.setAsk([this](FileAsk::For, const QString &, const QString &) { ++dialogs; return chosen; });
        REQUIRE(writeFile(path(), QByteArray(script)));
        d.open(path());
        UPDRAFT_COMPARE(d.message(), QString());
        UPDRAFT_COMPARE(d.name(), QString("form.uds"));
    }
    QString path(const char *name = "form.uds") const { return dir.filePath(QLatin1String(name)); }
    QString text() { return d.text()->text(); }
    ide_ui::PagesDesk &p() { return *d.pages(); }
    FieldForm &f() { return *p().field(); }
    void set(const QString &text) { d.text()->setText(text); d.check(); }
    void label(const QString &t) { f().setLabel(t); f().leave(); }
    static void least(ide_ui::NeedRow *r, const QString &t) { r->setLeast(t); r->leave(); }
};

QString kindsOf(const char16_t *line, fleet::ScriptLexState *state = nullptr)
{
    fleet::ScriptLexState own;
    QString out;
    const std::u16string_view text(line);
    for (const auto &s : UdsLanguage().line(text, state ? state : &own))
        out += QString::number(int(s.kind)) + u':' + QString::fromUtf16(text.substr(std::size_t(s.offset), std::size_t(s.length)).data(), s.length) + u'|';
    return out;
}
QString span(Kind k, const char *text) { return QString::number(int(k)) + u':' + QLatin1String(text) + u'|'; }

} // namespace

class TstIdeDesk {
public:
    void theLanguageIsColoured()
    {
        UPDRAFT_COMPARE(kindsOf(u"Name \"a $INSTDIR\" ; b"), span(Kind::Keyword, "Name") + span(Kind::String, "\"a ") + span(Kind::Variable, "$INSTDIR") + span(Kind::String, "\"") + span(Kind::Comment, "; b"));
        UPDRAFT_COMPARE(kindsOf(u"  File /r *"), span(Kind::Builtin, "File") + span(Kind::Operator, "/r"));
        UPDRAFT_COMPARE(kindsOf(u"${If} ${IsWindows}"), span(Kind::Keyword, "${If}") + span(Kind::Variable, "${IsWindows}"));
        UPDRAFT_COMPARE(kindsOf(u"!define A 12"), span(Kind::Keyword, "!define") + span(Kind::Number, "12"));
        fleet::ScriptLexState s;
        UPDRAFT_COMPARE(kindsOf(u"Sleep /* a", &s), span(Kind::Builtin, "Sleep") + span(Kind::Comment, "/* a"));
        UPDRAFT_COMPARE(kindsOf(u"Name */ 1", &s), span(Kind::Comment, "Name */"));
        for (const char16_t *odd : {u"$", u"\"", u"'$", u"\"$(", u"${", u"$\\", u"a$\\", u"/", u"!", u":", u"\"a\"b\"c"}) kindsOf(odd);
    }

    void aNewScriptIsAWorkingOne()
    {
        IdeDesk d;
        UPDRAFT_COMPARE(d.count(), QString("No problems"));
        REQUIRE((!d.modified() && d.problems().isEmpty() && d.path().isEmpty()));
        UPDRAFT_COMPARE(d.title(), QString("Untitled – Updraft IDE"));
        UPDRAFT_COMPARE(d.pages()->page(), -1);
        UPDRAFT_COMPARE(int(d.place()), int(IdeDesk::Script));
    }

    void problemsAreListed()
    {
        Bench b;
        QSignalSpy checked(&b.d, &IdeDesk::checked);
        b.d.text()->setText(b.text().replace("FileWrite", "FileWrte"));
        REQUIRE(b.d.problems().isEmpty());
        UPDRAFT_TRY(b.d.problems().size() == 1, 5000);           // by itself, when typing stops
        UPDRAFT_COMPARE(b.d.count(), QString("1 problem"));
        REQUIRE(b.d.problems()[0].toMap()["text"].toString().startsWith("Line 19: "));
        UPDRAFT_COMPARE(b.d.problems()[0].toMap()["line"].toInt(), 19);
        b.d.goToLine(19);
        UPDRAFT_COMPARE(b.d.position(), QString("Line 19, column 1"));
        QSignalSpy made(&b.d, &IdeDesk::previewMade), asked(&b.d, &IdeDesk::buildAsked);
        b.d.preview();
        REQUIRE((made.isEmpty() && b.d.message().startsWith("Can't preview")));
        b.d.askBuild();
        REQUIRE((asked.isEmpty() && b.d.message().startsWith("Can't build")));

        // one in another file is said with its name, and has no line here
        REQUIRE(writeFile(b.path("part.uds"), "Nonsense\n"));
        b.set(QString::fromLatin1(kForm) + "!include \"part.uds\"\n");
        REQUIRE(b.d.problems()[0].toMap()["text"].toString().startsWith("part.uds, line 1: "));
        UPDRAFT_COMPARE(b.d.problems()[0].toMap()["line"].toInt(), 0);
    }

    void aLineToGoToIsChecked()
    {
        Bench b;
        UPDRAFT_COMPARE(b.d.lineProblem("3"), QString());
        UPDRAFT_COMPARE(b.d.lineProblem(""), QString());
        for (const char *bad : {"0", "-1", "99", "x"}) UPDRAFT_COMPARE(b.d.lineProblem(bad), QString("A number from 1 to 21"));
    }

    void aFieldIsChangedInTheScript()
    {
        Bench b;
        const QString before = b.text();
        UPDRAFT_COMPARE(b.p().rows().size(), 3);
        UPDRAFT_COMPARE(b.f().label(), QString("Your name"));
        b.f().setLabel("Who are you?");
        UPDRAFT_COMPARE(b.text(), before);                       // while it is typed the script waits
        b.f().leave();
        REQUIRE(b.text().contains("  Field text WHO \"Who are you?\" \"anon\" /required   ; first\n"));
        REQUIRE(b.d.modified());
        b.f().setVariable("person");
        b.f().leave();
        REQUIRE(b.text().contains("Var PERSON    ; who\n"));
        REQUIRE(b.text().contains("who.txt\" \"$PERSON\""));
        b.d.undo();                                              // one step each
        REQUIRE(b.text().contains("Var WHO    ; who\n"));
        REQUIRE(b.text().contains("Who are you?"));
        b.d.undo();
        UPDRAFT_COMPARE(b.text(), before);
        UPDRAFT_COMPARE(b.f().label(), QString("Your name"));    // the form shows it at once
        b.d.redo();
        UPDRAFT_COMPARE(b.f().label(), QString("Who are you?"));
    }

    // What is wrong is said while it is typed and at its own place, and the script never gets it.
    void aPropertyIsJudgedWhileItIsTyped()
    {
        Bench b;
        const QString before = b.text();
        b.f().setVariable("INSTDIR");
        REQUIRE(!b.f().problems()[FieldForm::Variable].isEmpty());
        REQUIRE(b.f().problems()[FieldForm::Label].isEmpty());
        b.f().leave();
        UPDRAFT_COMPARE(b.text(), before);
        b.label("Nickname");                                     // the others go in all the same
        REQUIRE(b.text().contains("WHO \"Nickname\""));
        UPDRAFT_COMPARE(b.f().variable(), QString("INSTDIR"));   // and what is wrong stays to be put right
        REQUIRE(!b.f().problems()[FieldForm::Variable].isEmpty());
        b.f().setVariable("NICK");
        REQUIRE(b.f().problems()[FieldForm::Variable].isEmpty());
        b.f().setPattern("(");
        REQUIRE(!b.f().problems()[FieldForm::Pattern].isEmpty());
        b.p().pick(1);                                           // given up
        REQUIRE(b.text().contains("Field text NICK \"Nickname\""));
        REQUIRE(!b.text().contains("/pattern"));
        REQUIRE(b.p().said().startsWith("Left as it was: "));
        b.p().pick(0);
        UPDRAFT_COMPARE(b.f().pattern(), QString());
        REQUIRE(b.f().problems()[FieldForm::Pattern].isEmpty());
        b.p().setTitle("a\nb");
        const bool refused = !b.p().titleProblem().isEmpty();
        b.p().leaveTitle();
        REQUIRE((refused == b.text().contains("\"Options\"")));
    }

    void picksGoInAtOnce()
    {
        Bench b;
        b.f().setRequired(false);
        REQUIRE(b.text().contains("WHO \"Your name\" \"anon\"   ; first"));
        b.p().pick(1);
        REQUIRE((b.f().isCheck() && !b.f().on()));
        b.f().setOn(true);
        REQUIRE(b.text().contains("MORE \"More\" \"1\""));
        b.p().pick(2);
        UPDRAFT_COMPARE(b.f().conditions(), QStringList({"Always", "Only if “More” is ticked"}));
        UPDRAFT_COMPARE(b.f().condition(), 1);
        b.f().setLabel("More about it");                         // typed and not left: goes along
        b.f().setCondition(0);
        REQUIRE(b.text().contains("Field text DETAIL \"More about it\"\n"));
    }

    void fieldsAreAddedMovedAndRemoved()
    {
        Bench b;
        QSignalSpy added(&b.p(), &ide_ui::PagesDesk::fieldAdded);
        for (const char *kind : {"text", "check", "dir", "combo", "radio"}) b.p().addField(kind);
        UPDRAFT_COMPARE(added.count(), 5);
        UPDRAFT_COMPARE(b.p().rows().size(), 8);
        UPDRAFT_COMPARE(b.d.count(), QString("No problems"));
        UPDRAFT_COMPARE(b.p().picked(), 7);
        b.f().setChoices("Red\nGreen\n\nBlue");
        b.d.save();                                              // not left yet: it goes in first
        REQUIRE(b.text().contains("/options \"Red|Green|Blue\""));
        UPDRAFT_COMPARE(b.f().options(), QStringList({"Red", "Green", "Blue"}));
        b.f().setOption(1);
        REQUIRE(b.text().contains("\"Green\" /options"));
        b.f().setChoices("Red\nBlue");                           // the default is gone, so it is the first
        b.f().leave();
        REQUIRE(!b.text().contains("Green"));
        REQUIRE(b.text().split('\n')[b.d.text()->line() - 1].contains("CHOICE1"));
        b.p().moveBy(-1);
        UPDRAFT_COMPARE(b.p().picked(), 6);
        UPDRAFT_COMPARE(b.f().label(), QString("New choice"));
        b.p().remove();
        UPDRAFT_COMPARE(b.p().rows().size(), 7);
        REQUIRE(!b.text().contains("CHOICE1"));
        UPDRAFT_COMPARE(b.d.count(), QString("No problems"));
    }

    void aFieldIsMovedOverSeveralAtOnce()
    {
        Bench b;
        for (const char *kind : {"text", "check", "dir"}) b.p().addField(kind);
        const QString before = b.text();
        b.p().moveTo(3);
        UPDRAFT_COMPARE(b.p().picked(), 3);
        UPDRAFT_COMPARE(b.d.count(), QString("No problems"));
        REQUIRE(b.text().indexOf("Field dir") < b.text().indexOf("Field text TEXT1"));
        b.d.undo();                                              // as one step
        UPDRAFT_COMPARE(b.text(), before);
        b.p().pick(2);                                           // it is shown by the box above it, and can't go over that
        b.p().moveTo(0);
        UPDRAFT_COMPARE(b.text(), before);
        REQUIRE(!b.p().said().isEmpty());
        UPDRAFT_COMPARE(b.p().picked(), 2);
        b.p().pick(0);
        UPDRAFT_COMPARE(b.p().whyNotUp(), QString("It is the first"));
    }

    void aPageIsAddedToAScriptWithoutAny()
    {
        IdeDesk d;
        d.addPage();
        UPDRAFT_COMPARE(int(d.place()), int(IdeDesk::Pages));
        UPDRAFT_COMPARE(d.pages()->rows().size(), 1);
        UPDRAFT_COMPARE(d.count(), QString("No problems"));
        d.pages()->setTitle("Your details");
        d.pages()->leaveTitle();
        REQUIRE(d.text()->text().contains("Page custom \"options\" \"Your details\"\n"));
        d.addPage();
        UPDRAFT_COMPARE(d.pages()->titles(), QStringList({"Your details", "Options"}));
        UPDRAFT_COMPARE(d.pages()->page(), 1);
        UPDRAFT_COMPARE(d.count(), QString("No problems"));
        REQUIRE(!d.pages()->whyNotRemove().isEmpty());           // its only field
        d.pages()->removePage();
        UPDRAFT_COMPARE(d.pages()->titles(), QStringList({"Your details"}));
        d.pages()->removePage();
        UPDRAFT_COMPARE(d.pages()->said(), QString());
        UPDRAFT_COMPARE(d.pages()->page(), -1);
        UPDRAFT_COMPARE(d.pages()->rows().size(), 0);
    }

    // The page is shown as a person will see it; what is edited is the script's own.
    void theDrawingShowsNamesFilledIn()
    {
        Bench b;
        UPDRAFT_COMPARE(b.p().program(), QString("Form Setup"));
        b.set(b.text().replace("\"Your name\"", "\"Your name in $NAME\"").replace("Name \"Form\"", "!define APP \"Acme\"\nName \"${APP}\""));
        UPDRAFT_COMPARE(b.p().program(), QString("Acme Setup"));
        REQUIRE(b.p().rows()[0].toMap()["name"].toString().contains("Your name in Acme"));
        UPDRAFT_COMPARE(b.f().label(), QString("Your name in $NAME"));
    }

    void requirementsAreWrittenIntoTheScript()
    {
        Bench b;
        auto &n = *b.d.needs();
        const QString before = b.text();
        n.row("macos")->setOn(true);
        b.least(n.row("macos"), "12");
        n.row("linux")->setOn(true);
        REQUIRE(b.text().contains("InstallDir \"$APPDIR/Form\"\nRequires os \"macos>=12\" linux\nVar WHO"));
        b.least(n.row("memory"), "4 GB");
        n.row("diskspace")->setLeast("lots");
        REQUIRE(n.row("diskspace")->leastProblem().contains("takes one size"));   // while it is typed
        n.row("diskspace")->leave();
        REQUIRE(!b.text().contains("diskspace"));
        b.least(n.row("diskspace"), "500MB");
        REQUIRE(n.row("diskspace")->leastProblem().isEmpty());
        n.addRuntime(3);
        b.least(n.programs()[0], "8.0");
        n.addProgram();
        n.programs()[1]->setName("pyth on");
        REQUIRE((!n.programs()[1]->nameProblem().isEmpty() && n.programs()[1]->leastProblem().isEmpty()));
        n.programs()[1]->setName("python3");
        n.programs()[1]->setLeast("new");
        REQUIRE((n.programs()[1]->nameProblem().isEmpty() && !n.programs()[1]->leastProblem().isEmpty()));
        b.least(n.programs()[1], "3.10");
        REQUIRE(b.text().contains("Requires memory \"4 GB\"\nRequires diskspace 500MB\nRequires runtime dotnet 8.0\nRequires command \"python3>=3.10\"\n"));
        UPDRAFT_COMPARE(b.d.count(), QString("No problems"));

        n.programs()[0]->remove();
        REQUIRE(!b.text().contains("dotnet"));
        UPDRAFT_COMPARE(n.programs().size(), 1);
        n.programs()[0]->remove();
        b.least(n.row("memory"), "");
        b.least(n.row("diskspace"), "");
        n.row("macos")->setOn(false);
        n.row("linux")->setOn(false);
        UPDRAFT_COMPARE(b.text(), before);
    }

    // What a form can't change is shown, and each line knows its form.
    void whatTheFormsDoNotUnderstandStays()
    {
        Bench b;
        const QString before = b.text();
        b.set(before + "!ifdef X\nRequires os linux\n!endif\nRequires memory ${NEED}\n");
        auto &n = *b.d.needs();
        UPDRAFT_COMPARE(n.programs().size(), 2);
        REQUIRE(n.row("memory")->least().isEmpty());
        REQUIRE(!n.programs()[1]->editable());
        b.d.goToLine(10);
        REQUIRE(b.d.formHere());
        b.d.openForm();
        UPDRAFT_COMPARE(int(b.d.place()), int(IdeDesk::Pages));
        b.d.goToLine(int(before.count('\n')) + 2);
        UPDRAFT_COMPARE(int(b.d.place()), int(IdeDesk::Script));
        b.d.openForm();
        UPDRAFT_COMPARE(int(b.d.place()), int(IdeDesk::Needs));
        b.d.goToLine(1);
        REQUIRE(!b.d.formHere());
        b.set(QString(before).replace("Var WHO ", "Requires os Linux \"macos>=12\"\nVar WHO "));
        const QString own = b.text();
        n.row("macos")->leave();                                 // another order and case is the writer's own
        UPDRAFT_COMPARE(b.text(), own);
    }

    void thisComputerIsChecked()
    {
        const QString os = QString::fromStdString(base::Platform::currentPlatformId()).section('-', 0, 0);
        const QByteArray script = QByteArray("Product a\nName A\nVersion 1.0.0\nInstallDir \"$TEMP/updraft-never\"\nRequires os ") + os.toUtf8()
                                  + "\nRequires memory 1MB\nRequires diskspace 900000TB\nRequires check No\nSection s\nSectionEnd\nFunction No\n  Abort \"Close it first.\"\nFunctionEnd\n";
        Bench b(script.constData());
        auto &n = *b.d.needs();
        QSignalSpy checked(&n, &ide_ui::NeedsForm::checked);
        n.checkHere();
        REQUIRE(checked.wait(20000));
        UPDRAFT_COMPARE(n.results().size(), 4);
        const auto said = [&](int i) { return n.results()[i].toMap()["text"].toString(); };
        REQUIRE(said(1).contains("of memory"));
        REQUIRE(said(2).contains("Not enough disk space"));
        UPDRAFT_COMPARE(said(3), QString("Close it first."));
        b.least(n.row("memory"), "2MB");
        REQUIRE(n.results().isEmpty());                          // no longer what the script says
    }

    void aBuildMakesAPackageThatInstalls()
    {
        Bench b;
        REQUIRE(QDir(b.dir.path()).mkpath("payload"));
        REQUIRE(writeFile(b.path("payload/app.txt"), "hello"));
        QSignalSpy built(&b.d, &IdeDesk::built), asked(&b.d, &IdeDesk::buildAsked), again(&b.d, &IdeDesk::replaceAsked);
        b.d.askBuild();
        UPDRAFT_COMPARE(asked.count(), 1);
        auto &f = *b.d.form();
        const QString platform = QString::fromStdString(base::Platform::currentPlatformId()), name = "form-1.0.0-" + platform + ".upkg";
        UPDRAFT_COMPARE(f.payload(), b.path("payload"));         // it is beside the script
        UPDRAFT_COMPARE(f.fileName(), name);
        f.setFolder(b.path("out"));                              // made when it is needed
        b.d.build();
        REQUIRE(b.d.building());
        REQUIRE((!built.isEmpty() || built.wait(30000)));
        const QString file = built.first().first().toString();
        REQUIRE_MESSAGE(!file.isEmpty(), qPrintable(b.d.message()));
        UPDRAFT_COMPARE(file, b.path("out/") + name);
        REQUIRE((b.d.canShow() && b.d.message().startsWith("Built " + name)));
        QUrl shown;
        b.d.setShow([&](const QUrl &u) { shown = u; });
        b.d.show();
        UPDRAFT_COMPARE(shown.toLocalFile(), b.path("out"));
        setup::SetupOptions o;
        o.package = file.toStdString();
        o.sandbox = b.path("box").toStdString();
        o.instDir = b.path("box/inst").toStdString();
        setup::SetupSession s(o);
        std::string why;
        REQUIRE_MESSAGE(s.load(&why), why);
        UPDRAFT_COMPARE(s.program().product, std::string("form"));

        // the same again: only when it is said
        const QByteArray first = readAll(file);
        REQUIRE(writeFile(b.path("payload/app.txt"), "hello again"));
        built.clear();
        b.d.askBuild();
        REQUIRE(f.replaces());
        b.d.build();
        UPDRAFT_COMPARE(again.count(), 1);
        REQUIRE((!b.d.building() && readAll(file) == first));
        b.d.build(true);
        REQUIRE((!built.isEmpty() || built.wait(30000)));
        REQUIRE(readAll(file) != first);
        UPDRAFT_COMPARE(QDir(b.path("out")).entryList(QDir::Files).size(), 1);
        IdeDesk later(&b.settings);                              // what was chosen is remembered
        later.open(b.path());
        later.askBuild();
        UPDRAFT_COMPARE(later.form()->folder(), b.path("out"));
    }

    void whatABuildNeedsIsJudgedWhileItIsTyped()
    {
        Bench b;
        b.d.askBuild();
        auto &f = *b.d.form();
        UPDRAFT_COMPARE(f.whyNot(), QString("Choose the files folder"));
        UPDRAFT_COMPARE(f.payloadProblem(), QString());          // nothing was typed yet
        f.setPayload(b.path("nowhere"));
        UPDRAFT_COMPARE(f.payloadProblem(), QString("There is no such folder"));
        REQUIRE(QDir(b.dir.path()).mkpath("files/in"));
        b.chosen = b.path("files");
        f.choosePayload();
        UPDRAFT_COMPARE(f.payloadProblem(), QString());
        f.setFolder(b.path("files/in"));
        UPDRAFT_COMPARE(f.folderProblem(), QString("This is inside the files folder"));
        f.setFolder(b.path("form.uds"));
        UPDRAFT_COMPARE(f.folderProblem(), QString("form.uds is a file"));
        QSignalSpy built(&b.d, &IdeDesk::built);
        b.d.build();
        REQUIRE((!b.d.building() && built.isEmpty()));
        f.setFolder("");
        UPDRAFT_COMPARE(f.whyNot(), QString("Choose where to save"));
        f.setFolder(b.path("out"));
        UPDRAFT_COMPARE(f.whyNot(), QString());
        const int linux64 = int(f.platforms().size()) - 2;
        f.setPlatform(linux64);
        UPDRAFT_COMPARE(f.fileName(), QString("form-1.0.0-linux-x64.upkg"));
    }

    void aBuildCanBeStopped()
    {
        Bench b;
        REQUIRE(QDir(b.dir.path()).mkpath("payload"));
        QByteArray big(48 * 1024 * 1024, Qt::Uninitialized);
        quint32 x = 1;
        for (char &c : big) { x = x * 1664525u + 1013904223u; c = char(x >> 24); }
        REQUIRE(writeFile(b.path("payload/big.bin"), big));
        b.d.askBuild();
        b.d.form()->setFolder(b.path("out"));
        QSignalSpy built(&b.d, &IdeDesk::built);
        b.d.build();
        REQUIRE(b.d.stoppable());
        UPDRAFT_TRY(b.d.progress() > 0, 30000);
        b.d.stop();
        REQUIRE(!b.d.stoppable());
        REQUIRE((!built.isEmpty() || built.wait(30000)));
        UPDRAFT_COMPARE(built.first().first().toString(), QString());
        UPDRAFT_COMPARE(b.d.message(), QString("Stopped. Nothing was made."));
        REQUIRE((!b.d.building() && QDir(b.path("out")).entryList(QDir::Files).isEmpty()));
    }

    void unsavedTextIsAskedAbout()
    {
        Bench b;
        QSignalSpy asked(&b.d, &IdeDesk::unsavedAsked), close(&b.d, &IdeDesk::closeWanted);
        REQUIRE(b.d.mayClose());
        UPDRAFT_COMPARE(asked.count(), 0);
        const auto edit = [&] { b.d.pages()->pick(0); b.label("Edited " + QString::number(asked.count())); };
        edit();
        REQUIRE((!b.d.mayClose() && asked.count() == 1));
        b.d.answerUnsaved(IdeDesk::Cancel);
        REQUIRE((close.isEmpty() && b.d.modified()));
        REQUIRE(!b.d.mayClose());
        b.d.answerUnsaved(IdeDesk::Save);
        UPDRAFT_COMPARE(close.count(), 1);
        REQUIRE(b.d.mayClose());
        REQUIRE(readAll(b.path()).contains("Edited 0"));

        edit();                                                  // discarded: not in the file, and not here either
        REQUIRE(!b.d.mayClose());
        b.d.answerUnsaved(IdeDesk::Discard);
        UPDRAFT_COMPARE(close.count(), 2);
        REQUIRE((b.d.mayClose() && b.text().contains("Edited 0") && !b.text().contains("Edited 2")));

        edit();                                                  // another file, a new one, and one that is not there
        b.d.open(b.path("gone.uds"));
        UPDRAFT_COMPARE(b.d.name(), QString("form.uds"));
        b.d.answerUnsaved(IdeDesk::Discard);
        REQUIRE((b.d.message().startsWith("Can't open gone.uds") && b.d.modified()));
        b.d.newScript();
        b.d.answerUnsaved(IdeDesk::Cancel);
        UPDRAFT_COMPARE(b.d.name(), QString("form.uds"));
        b.d.newScript();
        b.d.answerUnsaved(IdeDesk::Discard);
        UPDRAFT_COMPARE(b.d.name(), QString("Untitled"));

        b.d.addPage();                                           // without a file the answer Save asks for one
        b.d.newScript();
        b.d.answerUnsaved(IdeDesk::Save);
        REQUIRE((b.dialogs == 1 && b.d.modified()));             // no file was chosen, so nothing goes
        b.chosen = b.path("new.uds");
        b.d.newScript();
        b.d.answerUnsaved(IdeDesk::Save);
        REQUIRE((!b.d.modified() && readAll(b.path("new.uds")).contains("Page custom")));
    }

    void lineEndingsStay()
    {
        QByteArray crlf("\xEF\xBB\xBF");
        crlf += QByteArray(kForm).replace("\n", "\r\n");
        Bench b(crlf.constData());
        REQUIRE(b.d.save());
        UPDRAFT_COMPARE(readAll(b.path()), crlf);
    }

    void recentFilesAreOffered()
    {
        Bench b;
        for (int i = 0; i < 10; ++i) {
            const QString p = b.dir.filePath(QString::number(i) + ".uds");
            REQUIRE(writeFile(p, "Product a\n"));
            b.d.open(p);
        }
        UPDRAFT_COMPARE(b.d.recent().size(), 8);
        REQUIRE(b.d.recent().first().endsWith("/9.uds"));
        b.d.open(b.path("5.uds"));
        UPDRAFT_COMPARE(b.d.recent().size(), 8);
        REQUIRE(b.d.recent().first().endsWith("/5.uds"));
        IdeDesk later(&b.settings);
        UPDRAFT_COMPARE(later.recent(), b.d.recent());
        REQUIRE(QFile::remove(b.path("9.uds")));
        later.open(b.path("9.uds"));
        REQUIRE(!later.recent().contains(b.path("9.uds")));      // it is gone
    }

    void theExamplesOpen()
    {
        for (const char *name : {"integrated-app/integrated.uds", "hello-app/hello.uds"}) {
            IdeDesk d;
            d.open(QStringLiteral(UPDRAFT_EXAMPLES_DIR "/") + name);
            REQUIRE_MESSAGE(!d.count().contains("problem ") , qPrintable(d.count()));
            REQUIRE((!d.modified() && !d.path().isEmpty()));
            if (d.pages()->page() < 0) d.addPage();
            QElapsedTimer t;                                     // a property is judged with every letter
            t.start();
            for (int i = 0; i < 20; ++i) d.pages()->field()->setLabel(QString::number(i));
            REQUIRE_MESSAGE(t.elapsed() < 20 * 50, qPrintable(QString::number(t.elapsed())));
        }
    }
};

UPDRAFT_CASE(TstIdeDesk, theLanguageIsColoured)
UPDRAFT_CASE(TstIdeDesk, aNewScriptIsAWorkingOne)
UPDRAFT_CASE(TstIdeDesk, problemsAreListed)
UPDRAFT_CASE(TstIdeDesk, aLineToGoToIsChecked)
UPDRAFT_CASE(TstIdeDesk, aFieldIsChangedInTheScript)
UPDRAFT_CASE(TstIdeDesk, aPropertyIsJudgedWhileItIsTyped)
UPDRAFT_CASE(TstIdeDesk, picksGoInAtOnce)
UPDRAFT_CASE(TstIdeDesk, fieldsAreAddedMovedAndRemoved)
UPDRAFT_CASE(TstIdeDesk, aFieldIsMovedOverSeveralAtOnce)
UPDRAFT_CASE(TstIdeDesk, aPageIsAddedToAScriptWithoutAny)
UPDRAFT_CASE(TstIdeDesk, theDrawingShowsNamesFilledIn)
UPDRAFT_CASE(TstIdeDesk, requirementsAreWrittenIntoTheScript)
UPDRAFT_CASE(TstIdeDesk, whatTheFormsDoNotUnderstandStays)
UPDRAFT_CASE(TstIdeDesk, thisComputerIsChecked)
UPDRAFT_CASE(TstIdeDesk, aBuildMakesAPackageThatInstalls)
UPDRAFT_CASE(TstIdeDesk, whatABuildNeedsIsJudgedWhileItIsTyped)
UPDRAFT_CASE(TstIdeDesk, aBuildCanBeStopped)
UPDRAFT_CASE(TstIdeDesk, unsavedTextIsAskedAbout)
UPDRAFT_CASE(TstIdeDesk, lineEndingsStay)
UPDRAFT_CASE(TstIdeDesk, recentFilesAreOffered)
UPDRAFT_CASE(TstIdeDesk, theExamplesOpen)
