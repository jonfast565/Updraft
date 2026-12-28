// The script IDE without its window: the script and its forms stay one text, every property is judged while it is
// typed, files are never lost without a question, and a build makes a package that loads, replaces nothing unasked and
// can be stopped.
#include "../support/QtTestUtil.h"
#include "IdeDeskBench.h"
#include "IdeScripts.h"
#include "support/Test.h"
#include "updraft/base/Platform.h"
#include "updraft/ide_ui/IdeTabs.h"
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
using ide_ui::IdeTabs;
using ide_ui::UdsLanguage;
using Kind = code_edit::ScriptToken;
using test::kForm;
using test::readAll;
using test::writeFile;

namespace
{

QString kindsOf(const char16_t* line, fleet::ScriptLexState* state = nullptr)
{
    fleet::ScriptLexState own;
    QString out;

    const std::u16string_view text(line);
    for (const auto& s : UdsLanguage().line(text, state ? state : &own))
    {
        out += QString::number(int(s.kind)) + u':' +
               QString::fromUtf16(text.substr(std::size_t(s.offset), std::size_t(s.length)).data(), s.length) + u'|';
    }

    return out;
}

QString span(Kind k, const char* text)
{
    return QString::number(int(k)) + u':' + QLatin1String(text) + u'|';
}

}

class TstIdeDesk
{
public:
    void theLanguageIsColoured()
    {
        UPDRAFT_COMPARE(kindsOf(u"Name \"a $INSTDIR\" ; b"), span(Kind::Keyword, "Name") + span(Kind::String, "\"a ") +
                                                                 span(Kind::Variable, "$INSTDIR") +
                                                                 span(Kind::String, "\"") + span(Kind::Comment, "; b"));
        UPDRAFT_COMPARE(kindsOf(u"  File /r *"), span(Kind::Builtin, "File") + span(Kind::Operator, "/r"));
        UPDRAFT_COMPARE(kindsOf(u"${If} ${IsWindows}"),
                        span(Kind::Keyword, "${If}") + span(Kind::Variable, "${IsWindows}"));
        UPDRAFT_COMPARE(kindsOf(u"!define A 12"), span(Kind::Keyword, "!define") + span(Kind::Number, "12"));

        fleet::ScriptLexState state;

        UPDRAFT_COMPARE(kindsOf(u"Sleep /* a", &state), span(Kind::Builtin, "Sleep") + span(Kind::Comment, "/* a"));
        UPDRAFT_COMPARE(kindsOf(u"Name */ 1", &state), span(Kind::Comment, "Name */"));

        for (const char16_t* odd :
             { u"$", u"\"", u"'$", u"\"$(", u"${", u"$\\", u"a$\\", u"/", u"!", u":", u"\"a\"b\"c" })
        {
            kindsOf(odd);
        }
    }

    void aNewScriptIsAWorkingOne()
    {
        IdeDesk desk;

        UPDRAFT_COMPARE(desk.count(), QString("No problems"));
        REQUIRE((!desk.modified() && desk.problems().isEmpty() && desk.path().isEmpty()));
        UPDRAFT_COMPARE(desk.name(), QString("Untitled"));
        UPDRAFT_COMPARE(desk.pages()->page(), -1);
        UPDRAFT_COMPARE(int(desk.place()), int(IdeDesk::Script));
    }

    void problemsAreListed()
    {
        IdeDeskBench bench;
        QSignalSpy checked(&bench.d, &IdeDesk::checked);

        bench.d.text()->setText(bench.text().replace("FileWrite", "FileWrte"));
        REQUIRE(bench.d.problems().isEmpty());
        UPDRAFT_TRY(bench.d.problems().size() == 1, 5000); // by itself, when typing stops
        UPDRAFT_COMPARE(bench.d.count(), QString("1 problem"));
        REQUIRE(bench.d.problems()[0].toMap()["text"].toString().startsWith("Line 19: "));
        UPDRAFT_COMPARE(bench.d.problems()[0].toMap()["line"].toInt(), 19);
        bench.d.goToLine(19);
        UPDRAFT_COMPARE(bench.d.position(), QString("Line 19, column 1"));

        QSignalSpy made(&bench.d, &IdeDesk::previewMade);
        QSignalSpy asked(&bench.d, &IdeDesk::buildAsked);

        bench.d.preview();
        REQUIRE((made.isEmpty() && bench.d.message().startsWith("Can't preview")));
        bench.d.askBuild();
        REQUIRE((asked.isEmpty() && bench.d.message().startsWith("Can't build")));

        // one in another file is said with its name, and has no line here
        REQUIRE(writeFile(bench.path("part.uds"), "Nonsense\n"));
        bench.set(QString::fromLatin1(kForm) + "!include \"part.uds\"\n");
        REQUIRE(bench.d.problems()[0].toMap()["text"].toString().startsWith("part.uds, line 1: "));
        UPDRAFT_COMPARE(bench.d.problems()[0].toMap()["line"].toInt(), 0);
    }

    void aLineToGoToIsChecked()
    {
        IdeDeskBench bench;

        UPDRAFT_COMPARE(bench.d.lineProblem("3"), QString());
        UPDRAFT_COMPARE(bench.d.lineProblem(""), QString());

        for (const char* bad : { "0", "-1", "99", "x" })
        {
            UPDRAFT_COMPARE(bench.d.lineProblem(bad), QString("A number from 1 to 21"));
        }
    }

    void aFieldIsChangedInTheScript()
    {
        IdeDeskBench bench;
        const QString before = bench.text();

        UPDRAFT_COMPARE(bench.p().rows().size(), 3);
        UPDRAFT_COMPARE(bench.f().label(), QString("Your name"));
        bench.f().setLabel("Who are you?");
        UPDRAFT_COMPARE(bench.text(), before); // while it is typed the script waits
        bench.f().leave();
        REQUIRE(bench.text().contains("  Field text WHO \"Who are you?\" \"anon\" /required   ; first\n"));
        REQUIRE(bench.d.modified());
        bench.f().setVariable("person");
        bench.f().leave();
        REQUIRE(bench.text().contains("Var PERSON    ; who\n"));
        REQUIRE(bench.text().contains("who.txt\" \"$PERSON\""));
        bench.d.undo(); // one step each
        REQUIRE(bench.text().contains("Var WHO    ; who\n"));
        REQUIRE(bench.text().contains("Who are you?"));
        bench.d.undo();
        UPDRAFT_COMPARE(bench.text(), before);
        UPDRAFT_COMPARE(bench.f().label(), QString("Your name")); // the form shows it at once
        bench.d.redo();
        UPDRAFT_COMPARE(bench.f().label(), QString("Who are you?"));
    }

    // What is wrong is said while it is typed and at its own place, and the script never gets it.
    void aPropertyIsJudgedWhileItIsTyped()
    {
        IdeDeskBench bench;
        const QString before = bench.text();

        bench.f().setVariable("INSTDIR");
        REQUIRE(!bench.f().problems()[FieldForm::Variable].isEmpty());
        REQUIRE(bench.f().problems()[FieldForm::Label].isEmpty());
        bench.f().leave();
        UPDRAFT_COMPARE(bench.text(), before);
        bench.label("Nickname"); // the others go in all the same
        REQUIRE(bench.text().contains("WHO \"Nickname\""));
        UPDRAFT_COMPARE(bench.f().variable(), QString("INSTDIR")); // and what is wrong stays to be put right
        REQUIRE(!bench.f().problems()[FieldForm::Variable].isEmpty());
        bench.f().setVariable("NICK");
        REQUIRE(bench.f().problems()[FieldForm::Variable].isEmpty());
        bench.f().setPattern("(");
        REQUIRE(!bench.f().problems()[FieldForm::Pattern].isEmpty());
        bench.p().pick(1); // given up
        REQUIRE(bench.text().contains("Field text NICK \"Nickname\""));
        REQUIRE(!bench.text().contains("/pattern"));
        REQUIRE(bench.p().said().startsWith("Left as it was: "));
        bench.p().pick(0);
        UPDRAFT_COMPARE(bench.f().pattern(), QString());
        REQUIRE(bench.f().problems()[FieldForm::Pattern].isEmpty());
        bench.p().setTitle("a\nb");

        const bool refused = !bench.p().titleProblem().isEmpty();

        bench.p().leaveTitle();
        REQUIRE((refused == bench.text().contains("\"Options\"")));
    }

    void picksGoInAtOnce()
    {
        IdeDeskBench bench;

        bench.f().setRequired(false);
        REQUIRE(bench.text().contains("WHO \"Your name\" \"anon\"   ; first"));
        bench.p().pick(1);
        REQUIRE((bench.f().isCheck() && !bench.f().on()));
        bench.f().setOn(true);
        REQUIRE(bench.text().contains("MORE \"More\" \"1\""));
        bench.p().pick(2);
        UPDRAFT_COMPARE(bench.f().conditions(), QStringList({ "Always", "Only if “More” is ticked" }));
        UPDRAFT_COMPARE(bench.f().condition(), 1);
        bench.f().setLabel("More about it"); // typed and not left: goes along
        bench.f().setCondition(0);
        REQUIRE(bench.text().contains("Field text DETAIL \"More about it\"\n"));
    }

    void fieldsAreAddedMovedAndRemoved()
    {
        IdeDeskBench bench;
        QSignalSpy added(&bench.p(), &ide_ui::PagesDesk::fieldAdded);

        for (const char* kind : { "text", "check", "dir", "combo", "radio" })
        {
            bench.p().addField(kind);
        }

        UPDRAFT_COMPARE(added.count(), 5);
        UPDRAFT_COMPARE(bench.p().rows().size(), 8);
        UPDRAFT_COMPARE(bench.d.count(), QString("No problems"));
        UPDRAFT_COMPARE(bench.p().picked(), 7);
        bench.f().setChoices("Red\nGreen\n\nBlue");
        bench.d.save(); // not left yet: it goes in first
        REQUIRE(bench.text().contains("/options \"Red|Green|Blue\""));
        UPDRAFT_COMPARE(bench.f().options(), QStringList({ "Red", "Green", "Blue" }));
        bench.f().setOption(1);
        REQUIRE(bench.text().contains("\"Green\" /options"));
        bench.f().setChoices("Red\nBlue"); // the default is gone, so it is the first
        bench.f().leave();
        REQUIRE(!bench.text().contains("Green"));
        REQUIRE(bench.text().split('\n')[bench.d.text()->line() - 1].contains("CHOICE1"));
        bench.p().moveBy(-1);
        UPDRAFT_COMPARE(bench.p().picked(), 6);
        UPDRAFT_COMPARE(bench.f().label(), QString("New choice"));
        bench.p().remove();
        UPDRAFT_COMPARE(bench.p().rows().size(), 7);
        REQUIRE(!bench.text().contains("CHOICE1"));
        UPDRAFT_COMPARE(bench.d.count(), QString("No problems"));
    }

    void aFieldIsMovedOverSeveralAtOnce()
    {
        IdeDeskBench bench;

        for (const char* kind : { "text", "check", "dir" })
        {
            bench.p().addField(kind);
        }

        const QString before = bench.text();

        bench.p().moveTo(3);
        UPDRAFT_COMPARE(bench.p().picked(), 3);
        UPDRAFT_COMPARE(bench.d.count(), QString("No problems"));
        REQUIRE(bench.text().indexOf("Field dir") < bench.text().indexOf("Field text TEXT1"));
        bench.d.undo(); // as one step
        UPDRAFT_COMPARE(bench.text(), before);
        bench.p().pick(2); // it is shown by the box above it, and can't go over that
        bench.p().moveTo(0);
        UPDRAFT_COMPARE(bench.text(), before);
        REQUIRE(!bench.p().said().isEmpty());
        UPDRAFT_COMPARE(bench.p().picked(), 2);
        bench.p().pick(0);
        UPDRAFT_COMPARE(bench.p().whyNotUp(), QString("It is the first"));
    }

    void aPageIsAddedToAScriptWithoutAny()
    {
        IdeDesk desk;

        desk.addPage();
        UPDRAFT_COMPARE(int(desk.place()), int(IdeDesk::Pages));
        UPDRAFT_COMPARE(desk.pages()->rows().size(), 1);
        UPDRAFT_COMPARE(desk.count(), QString("No problems"));
        desk.pages()->setTitle("Your details");
        desk.pages()->leaveTitle();
        REQUIRE(desk.text()->text().contains("Page custom \"options\" \"Your details\"\n"));
        desk.addPage();
        UPDRAFT_COMPARE(desk.pages()->titles(), QStringList({ "Your details", "Options" }));
        UPDRAFT_COMPARE(desk.pages()->page(), 1);
        UPDRAFT_COMPARE(desk.count(), QString("No problems"));
        REQUIRE(!desk.pages()->whyNotRemove().isEmpty()); // its only field
        desk.pages()->removePage();
        UPDRAFT_COMPARE(desk.pages()->titles(), QStringList({ "Your details" }));
        desk.pages()->removePage();
        UPDRAFT_COMPARE(desk.pages()->said(), QString());
        UPDRAFT_COMPARE(desk.pages()->page(), -1);
        UPDRAFT_COMPARE(desk.pages()->rows().size(), 0);
    }

    // The page is shown as a person will see it; what is edited is the script's own.
    void theDrawingShowsNamesFilledIn()
    {
        IdeDeskBench bench;

        UPDRAFT_COMPARE(bench.p().program(), QString("Form Setup"));
        bench.set(bench.text()
                      .replace("\"Your name\"", "\"Your name in $NAME\"")
                      .replace("Name \"Form\"", "!define APP \"Acme\"\nName \"${APP}\""));
        UPDRAFT_COMPARE(bench.p().program(), QString("Acme Setup"));
        REQUIRE(bench.p().rows()[0].toMap()["name"].toString().contains("Your name in Acme"));
        UPDRAFT_COMPARE(bench.f().label(), QString("Your name in $NAME"));
    }

    void requirementsAreWrittenIntoTheScript()
    {
        IdeDeskBench bench;
        auto& needs = *bench.d.needs();
        const QString before = bench.text();

        needs.row("macos")->setOn(true);
        bench.least(needs.row("macos"), "12");
        needs.row("linux")->setOn(true);
        REQUIRE(bench.text().contains("InstallDir \"$APPDIR/Form\"\nRequires os \"macos>=12\" linux\nVar WHO"));
        bench.least(needs.row("memory"), "4 GB");
        needs.row("diskspace")->setLeast("lots");
        REQUIRE(needs.row("diskspace")->leastProblem().contains("takes one size")); // while it is typed
        needs.row("diskspace")->leave();
        REQUIRE(!bench.text().contains("diskspace"));
        bench.least(needs.row("diskspace"), "500MB");
        REQUIRE(needs.row("diskspace")->leastProblem().isEmpty());
        needs.addRuntime(3);
        bench.least(needs.programs()[0], "8.0");
        needs.addProgram();
        needs.programs()[1]->setName("pyth on");
        REQUIRE((!needs.programs()[1]->nameProblem().isEmpty() && needs.programs()[1]->leastProblem().isEmpty()));
        needs.programs()[1]->setName("python3");
        needs.programs()[1]->setLeast("new");
        REQUIRE((needs.programs()[1]->nameProblem().isEmpty() && !needs.programs()[1]->leastProblem().isEmpty()));
        bench.least(needs.programs()[1], "3.10");
        REQUIRE(bench.text().contains(
            "Requires memory \"4 GB\"\nRequires diskspace 500MB\nRequires runtime dotnet 8.0\nRequires command \"python3>=3.10\"\n"));
        UPDRAFT_COMPARE(bench.d.count(), QString("No problems"));

        needs.programs()[0]->remove();
        REQUIRE(!bench.text().contains("dotnet"));
        UPDRAFT_COMPARE(needs.programs().size(), 1);
        needs.programs()[0]->remove();
        bench.least(needs.row("memory"), "");
        bench.least(needs.row("diskspace"), "");
        needs.row("macos")->setOn(false);
        needs.row("linux")->setOn(false);
        UPDRAFT_COMPARE(bench.text(), before);
    }

    // What a form can't change is shown, and each line knows its form.
    void whatTheFormsDoNotUnderstandStays()
    {
        IdeDeskBench bench;
        const QString before = bench.text();

        bench.set(before + "!ifdef X\nRequires os linux\n!endif\nRequires memory ${NEED}\n");

        auto& needs = *bench.d.needs();

        UPDRAFT_COMPARE(needs.programs().size(), 2);
        REQUIRE(needs.row("memory")->least().isEmpty());
        REQUIRE(!needs.programs()[1]->editable());
        bench.d.goToLine(10);
        REQUIRE(bench.d.formHere());
        bench.d.openForm();
        UPDRAFT_COMPARE(int(bench.d.place()), int(IdeDesk::Pages));
        bench.d.goToLine(int(before.count('\n')) + 2);
        UPDRAFT_COMPARE(int(bench.d.place()), int(IdeDesk::Script));
        bench.d.openForm();
        UPDRAFT_COMPARE(int(bench.d.place()), int(IdeDesk::Needs));
        bench.d.goToLine(1);
        REQUIRE(!bench.d.formHere());
        bench.set(QString(before).replace("Var WHO ", "Requires os Linux \"macos>=12\"\nVar WHO "));

        const QString own = bench.text();

        needs.row("macos")->leave(); // another order and case is the writer's own
        UPDRAFT_COMPARE(bench.text(), own);
    }

    void thisComputerIsChecked()
    {
        const QString os = QString::fromStdString(base::Platform::currentPlatformId()).section('-', 0, 0);
        const QByteArray script =
            QByteArray("Product a\nName A\nVersion 1.0.0\nInstallDir \"$TEMP/updraft-never\"\nRequires os ") +
            os.toUtf8() +
            "\nRequires memory 1MB\nRequires diskspace 900000TB\nRequires check No\nSection s\nSectionEnd\nFunction No\n  Abort \"Close it first.\"\nFunctionEnd\n";
        IdeDeskBench bench(script.constData());
        auto& needs = *bench.d.needs();
        QSignalSpy checked(&needs, &ide_ui::NeedsForm::checked);

        needs.checkHere();
        REQUIRE(checked.wait(20000));
        UPDRAFT_COMPARE(needs.results().size(), 4);

        const auto said = [&](int i)
        {
            return needs.results()[i].toMap()["text"].toString();
        };

        REQUIRE(said(1).contains("of memory"));
        REQUIRE(said(2).contains("Not enough disk space"));
        UPDRAFT_COMPARE(said(3), QString("Close it first."));
        bench.least(needs.row("memory"), "2MB");
        REQUIRE(needs.results().isEmpty()); // no longer what the script says
    }

    void aBuildMakesAPackageThatInstalls()
    {
        IdeDeskBench bench;

        REQUIRE(QDir(bench.dir.path()).mkpath("payload"));
        REQUIRE(writeFile(bench.path("payload/app.txt"), "hello"));

        QSignalSpy built(&bench.d, &IdeDesk::built);
        QSignalSpy asked(&bench.d, &IdeDesk::buildAsked);
        QSignalSpy again(&bench.d, &IdeDesk::replaceAsked);

        bench.d.askBuild();
        UPDRAFT_COMPARE(asked.count(), 1);

        auto& form = *bench.d.form();
        const QString platform = QString::fromStdString(base::Platform::currentPlatformId());
        const QString name = "form-1.0.0-" + platform + ".upkg";

        UPDRAFT_COMPARE(form.payload(), bench.path("payload")); // it is beside the script
        UPDRAFT_COMPARE(form.fileName(), name);
        form.setFolder(bench.path("out")); // made when it is needed
        bench.d.build();
        REQUIRE(bench.d.building());
        REQUIRE((!built.isEmpty() || built.wait(30000)));

        const QString file = built.first().first().toString();

        REQUIRE_MESSAGE(!file.isEmpty(), qPrintable(bench.d.message()));
        UPDRAFT_COMPARE(file, bench.path("out/") + name);
        REQUIRE((bench.d.canShow() && bench.d.message().startsWith("Built " + name)));

        QUrl shown;

        const auto show = [&](const QUrl& u)
        {
            shown = u;
        };

        bench.d.setShow(show);
        bench.d.show();
        UPDRAFT_COMPARE(shown.toLocalFile(), bench.path("out"));

        setup::SetupOptions options;
        options.package = file.toStdString();
        options.sandbox = bench.path("box").toStdString();
        options.instDir = bench.path("box/inst").toStdString();
        setup::SetupSession session(options);
        std::string why;

        REQUIRE_MESSAGE(session.load(&why), why);
        UPDRAFT_COMPARE(session.program().product, std::string("form"));

        // the same again: only when it is said
        const QByteArray first = readAll(file);

        REQUIRE(writeFile(bench.path("payload/app.txt"), "hello again"));
        built.clear();
        bench.d.askBuild();
        REQUIRE(form.replaces());
        bench.d.build();
        UPDRAFT_COMPARE(again.count(), 1);
        REQUIRE((!bench.d.building() && readAll(file) == first));
        bench.d.build(true);
        REQUIRE((!built.isEmpty() || built.wait(30000)));
        REQUIRE(readAll(file) != first);
        UPDRAFT_COMPARE(QDir(bench.path("out")).entryList(QDir::Files).size(), 1);

        IdeDesk later(&bench.settings); // what was chosen is remembered

        UPDRAFT_COMPARE(later.load(bench.path()), QString());
        later.askBuild();
        UPDRAFT_COMPARE(later.form()->folder(), bench.path("out"));
    }

    void whatABuildNeedsIsJudgedWhileItIsTyped()
    {
        IdeDeskBench bench;

        bench.d.askBuild();

        auto& form = *bench.d.form();

        UPDRAFT_COMPARE(form.whyNot(), QString("Choose the files folder"));
        UPDRAFT_COMPARE(form.payloadProblem(), QString()); // nothing was typed yet
        form.setPayload(bench.path("nowhere"));
        UPDRAFT_COMPARE(form.payloadProblem(), QString("There is no such folder"));
        REQUIRE(QDir(bench.dir.path()).mkpath("files/in"));
        bench.chosen = bench.path("files");
        form.choosePayload();
        UPDRAFT_COMPARE(form.payloadProblem(), QString());
        form.setFolder(bench.path("files/in"));
        UPDRAFT_COMPARE(form.folderProblem(), QString("This is inside the files folder"));
        form.setFolder(bench.path("form.uds"));
        UPDRAFT_COMPARE(form.folderProblem(), QString("form.uds is a file"));

        QSignalSpy built(&bench.d, &IdeDesk::built);

        bench.d.build();
        REQUIRE((!bench.d.building() && built.isEmpty()));
        form.setFolder("");
        UPDRAFT_COMPARE(form.whyNot(), QString("Choose where to save"));
        form.setFolder(bench.path("out"));
        UPDRAFT_COMPARE(form.whyNot(), QString());

        const int linux64 = int(form.platforms().size()) - 2;

        form.setPlatform(linux64);
        UPDRAFT_COMPARE(form.fileName(), QString("form-1.0.0-linux-x64.upkg"));
    }

    void aBuildCanBeStopped()
    {
        IdeDeskBench bench;

        REQUIRE(QDir(bench.dir.path()).mkpath("payload"));

        QByteArray big(48 * 1024 * 1024, Qt::Uninitialized);

        quint32 x = 1;
        for (char& c : big)
        {
            x = x * 1664525u + 1013904223u;
            c = char(x >> 24);
        }

        REQUIRE(writeFile(bench.path("payload/big.bin"), big));
        bench.d.askBuild();
        bench.d.form()->setFolder(bench.path("out"));

        QSignalSpy built(&bench.d, &IdeDesk::built);

        bench.d.build();
        REQUIRE(bench.d.stoppable());
        UPDRAFT_TRY(bench.d.progress() > 0, 30000);
        bench.d.stop();
        REQUIRE(!bench.d.stoppable());
        REQUIRE((!built.isEmpty() || built.wait(30000)));
        UPDRAFT_COMPARE(built.first().first().toString(), QString());
        UPDRAFT_COMPARE(bench.d.message(), QString("Stopped. Nothing was made."));
        REQUIRE((!bench.d.building() && QDir(bench.path("out")).entryList(QDir::Files).isEmpty()));
    }

    void unsavedTextIsAskedAbout()
    {
        IdeDeskBench bench;
        QSignalSpy asked(&bench.d, &IdeDesk::unsavedAsked);
        QSignalSpy close(&bench.d, &IdeDesk::freed);

        REQUIRE(bench.d.mayClose());
        UPDRAFT_COMPARE(asked.count(), 0);

        const auto edit = [&]
        {
            bench.d.pages()->pick(0);
            bench.label("Edited " + QString::number(asked.count()));
        };

        edit();
        REQUIRE((!bench.d.mayClose() && asked.count() == 1));
        bench.d.answerUnsaved(IdeDesk::Cancel);
        REQUIRE((close.isEmpty() && bench.d.modified()));
        REQUIRE(!bench.d.mayClose());
        bench.d.answerUnsaved(IdeDesk::Save);
        UPDRAFT_COMPARE(close.count(), 1);
        REQUIRE(bench.d.mayClose());
        REQUIRE(readAll(bench.path()).contains("Edited 0"));

        edit(); // discarded: not in the file, and not here either
        REQUIRE(!bench.d.mayClose());
        bench.d.answerUnsaved(IdeDesk::Discard);
        UPDRAFT_COMPARE(close.count(), 2);
        REQUIRE((bench.d.mayClose() && bench.text().contains("Edited 0") && !bench.text().contains("Edited 2")));

        bench.d.pages()->pick(0);
        bench.label("Kept");
        REQUIRE(bench.d.load(bench.path("gone.uds")).startsWith("Can't open gone.uds"));
        REQUIRE((bench.d.modified() && bench.d.name() == "form.uds")); // as it was

        IdeDesk fresh; // without a file the answer Save asks for one
        int dialogs = 0;
        QString chosen;

        const auto ask = [&](FileAsk::For, const QString&, const QString&)
        {
            ++dialogs;
            return chosen;
        };

        fresh.setAsk(ask);
        fresh.addPage();
        REQUIRE(!fresh.mayClose());
        fresh.answerUnsaved(IdeDesk::Save);
        REQUIRE((dialogs == 1 && fresh.modified())); // no file was chosen, so nothing goes
        chosen = bench.path("new.uds");
        REQUIRE(!fresh.mayClose());
        fresh.answerUnsaved(IdeDesk::Save);
        REQUIRE((!fresh.modified() && readAll(bench.path("new.uds")).contains("Page custom")));
    }

    // Every script has its tab, and what is unsaved in one is no business of the others.
    void severalScriptsAreOpen()
    {
        IdeDeskBench bench;
        IdeTabs tabs(&bench.settings);
        QStringList picks;

        const auto ask = [&](FileAsk::For, const QString&, const QString&)
        {
            return picks.isEmpty() ? QString() : picks.takeFirst();
        };

        tabs.setAsk(ask);

        const auto title = [&tabs](int i)
        {
            return tabs.index(i).data(IdeTabs::Title).toString();
        };

        const auto edit = [](IdeDesk* d)
        {
            d->text()->setText("Product \"x\"\n");
            d->text()->setModified(true);
        };

        REQUIRE((tabs.rowCount() == 1 && title(0) == "Untitled"));
        tabs.startNew();
        REQUIRE((title(1) == "Untitled 2" && tabs.frontTitle() == "Untitled 2"));
        tabs.open(bench.path()); // nothing was in it: it goes there
        REQUIRE((tabs.rowCount() == 2 && tabs.current() == 1 && title(1) == "form.uds" && title(0) == "Untitled"));
        REQUIRE(QDir(bench.dir.path()).mkpath("other"));
        REQUIRE(writeFile(bench.path("other/form.uds"), "Product \"other\"\n"));
        tabs.open(bench.path("other/form.uds"));
        REQUIRE((tabs.rowCount() == 3 && title(2) == "form.uds (other)" && title(1).startsWith("form.uds (")));
        tabs.open(bench.path("other/../form.uds")); // it is open already
        REQUIRE((tabs.rowCount() == 3 && tabs.current() == 1));
        tabs.step(-2);
        UPDRAFT_COMPARE(tabs.current(), 2);
        tabs.step(1);
        UPDRAFT_COMPARE(tabs.current(), 0);

        IdeDesk* form = tabs.at(1);

        tabs.choose(1);
        tabs.open(bench.path("gone.uds")); // no tab for a file that isn't there
        REQUIRE((tabs.rowCount() == 3 && tabs.desk() == form && form->message().startsWith("Can't open gone.uds")));
        picks << bench.path("other/form.uds");
        REQUIRE((!form->saveAs() && form->message().contains("open in another tab")));
        REQUIRE(readAll(bench.path("other/form.uds")).contains("other"));

        QSignalSpy leaving(&tabs, &IdeTabs::leaving);
        QSignalSpy close(&tabs, &IdeTabs::closeNow);

        edit(form);
        REQUIRE(tabs.index(1).data(IdeTabs::Edited).toBool());
        REQUIRE(!tabs.index(2).data(IdeTabs::Edited).toBool());
        tabs.choose(0);
        tabs.close(1); // asked where its text is seen
        REQUIRE((tabs.current() == 1 && tabs.rowCount() == 3));
        form->answerUnsaved(IdeDesk::Cancel);
        REQUIRE((tabs.rowCount() == 3 && form->modified()));
        tabs.close(2); // saved: without a question
        REQUIRE((tabs.rowCount() == 2 && leaving.count() == 1 && tabs.desk() == form));
        tabs.close(1);
        form->answerUnsaved(IdeDesk::Discard);
        REQUIRE((tabs.rowCount() == 1 && leaving.count() == 2 && tabs.current() == 0 && close.isEmpty()));
        REQUIRE(!readAll(bench.path()).contains("\"x\""));

        tabs.open(bench.path()); // the window: one question after the other
        tabs.open(bench.path("other/form.uds"));
        tabs.startNew();
        REQUIRE(tabs.rowCount() == 3);

        IdeDesk* one = tabs.at(0);
        IdeDesk* two = tabs.at(1);

        edit(one);
        edit(two);
        REQUIRE((!tabs.mayClose() && tabs.desk() == one));
        one->answerUnsaved(IdeDesk::Save);
        REQUIRE((close.isEmpty() && tabs.desk() == two));
        two->answerUnsaved(IdeDesk::Cancel);
        REQUIRE((close.isEmpty() && tabs.rowCount() == 3 && two->modified()));
        tabs.close(1); // not taken for an answer to the window
        two->answerUnsaved(IdeDesk::Save);
        REQUIRE((close.isEmpty() && tabs.rowCount() == 2));
        edit(one);
        REQUIRE(!tabs.mayClose());
        one->answerUnsaved(IdeDesk::Discard);
        UPDRAFT_COMPARE(close.count(), 1);
        REQUIRE((tabs.rowCount() == 1 && title(0) == "form.uds")); // the empty one is not kept
        REQUIRE(writeFile(bench.path(), "Product \"changed\"\n")); // by another program
        tabs.open(bench.path());
        REQUIRE((tabs.rowCount() == 1 && tabs.desk()->text()->text().contains("changed")));
        edit(tabs.desk());
        tabs.open(bench.path()); // what was typed stays
        REQUIRE(tabs.desk()->text()->text().contains("\"x\""));
        tabs.close(0);
        tabs.desk()->answerUnsaved(IdeDesk::Cancel);
        REQUIRE((close.count() == 1 && title(0) == "form.uds"));
        tabs.close(0);
        tabs.desk()->answerUnsaved(IdeDesk::Discard);
        UPDRAFT_COMPARE(close.count(), 2); // the last one takes the window with it, and is not there the next time
        REQUIRE((tabs.rowCount() == 1 && title(0) == "Untitled"));
    }

    void lineEndingsStay()
    {
        QByteArray crlf("\xEF\xBB\xBF");
        crlf += QByteArray(kForm).replace("\n", "\r\n");
        IdeDeskBench bench(crlf.constData());

        REQUIRE(bench.d.save());
        UPDRAFT_COMPARE(readAll(bench.path()), crlf);
    }

    void recentFilesAreOffered()
    {
        IdeDeskBench bench;
        IdeTabs tabs(&bench.settings);

        for (int i = 0; i < 10; ++i)
        {
            const QString filePath = bench.dir.filePath(QString::number(i) + ".uds");

            REQUIRE(writeFile(filePath, "Product a\n"));
            tabs.open(filePath);
        }

        UPDRAFT_COMPARE(tabs.rowCount(), 10);
        UPDRAFT_COMPARE(tabs.recent().size(), 8);
        REQUIRE(tabs.recent().first().endsWith("/9.uds"));
        tabs.open(bench.path("5.uds"));
        UPDRAFT_COMPARE(tabs.recent().size(), 8);
        REQUIRE(tabs.recent().first().endsWith("/5.uds"));

        IdeTabs later(&bench.settings);

        UPDRAFT_COMPARE(later.recent(), tabs.recent());
        REQUIRE(QFile::remove(bench.path("9.uds")));
        later.open(bench.path("9.uds"));
        REQUIRE(!later.recent().contains(bench.path("9.uds"))); // it is gone
    }

    void theExamplesOpen()
    {
        for (const char* name : { "integrated-app/integrated.uds", "hello-app/hello.uds" })
        {
            IdeDesk desk;

            UPDRAFT_COMPARE(desk.load(QStringLiteral(UPDRAFT_EXAMPLES_DIR "/") + QLatin1String(name)), QString());
            REQUIRE_MESSAGE(!desk.count().contains("problem "), qPrintable(desk.count()));
            REQUIRE((!desk.modified() && !desk.path().isEmpty()));

            if (desk.pages()->page() < 0)
            {
                desk.addPage();
            }

            QElapsedTimer timer; // a property is judged with every letter

            timer.start();

            for (int i = 0; i < 20; ++i)
            {
                desk.pages()->field()->setLabel(QString::number(i));
            }

            REQUIRE_MESSAGE(timer.elapsed() < 20 * 50, qPrintable(QString::number(timer.elapsed())));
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
UPDRAFT_CASE(TstIdeDesk, severalScriptsAreOpen)
UPDRAFT_CASE(TstIdeDesk, lineEndingsStay)
UPDRAFT_CASE(TstIdeDesk, recentFilesAreOffered)
UPDRAFT_CASE(TstIdeDesk, theExamplesOpen)
