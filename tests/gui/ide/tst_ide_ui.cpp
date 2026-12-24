// The script IDE: the script and its forms stay one text, problems are shown where they are, the preview touches nothing and a
// build makes a package that loads (offscreen). UPDRAFT_SCREENSHOTS=<dir> also saves it in light and dark mode.
#include "../support/QuickLook.h"
#include "QtTestUtil.h"
#include "Test.h"

#include "updraft/base/Platform.h"
#include "updraft/ide_ui/BuildDialog.h"
#include "updraft/ide_ui/IdeWindow.h"
#include "updraft/ide_ui/UdsLanguage.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/setup_ui/SetupWindow.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QElapsedTimer>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>

using namespace updraft;
using ide_ui::IdeWindow;
using ide_ui::UdsLanguage;
using Kind = code_edit::ScriptToken;
using test::readAll;
using test::writeFile;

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
    p.setColor(QPalette::PlaceholderText, QColor(0x9c, 0x9c, 0x9c));
    return p;
}

const char *const kForm = R"(Product "form"
Name "Form"
Version "1.0.0"
InstallDir "$APPDIR/Form"
Var WHO    ; who
Var MORE
Var DETAIL
Page welcome
Page custom "opts" "Options"
  Field text WHO "Your name" "anon" /required   ; first
  Field check MORE "More" "0"
  Field text DETAIL "Detail" /if MORE
PageEnd
Page instfiles
Page finish
Section "Main"
  SetOutPath "$INSTDIR"
  File /r "*"
  FileWrite "$INSTDIR/who.txt" "$WHO"
SectionEnd
)";

struct Bench {
    QTemporaryDir dir;
    QSettings settings{dir.filePath("s.ini"), QSettings::IniFormat};
    IdeWindow w{&settings};

    explicit Bench(const char *script = kForm)
    {
        REQUIRE(writeFile(dir.filePath("form.uds"), QByteArray(script)));
        UPDRAFT_COMPARE(w.openFile(dir.filePath("form.uds")), QString());
        w.show();
        w.activateWindow();
        REQUIRE(QTest::qWaitForWindowActive(&w));   // without it nothing has the focus
    }
    ~Bench() { w.setAskUnsaved([] { return IdeWindow::Unsaved::Discard; }); w.close(); }
    QString text() const { return w.edit()->toPlainText(); }
    ide_ui::FormDesigner &d() const { return *w.designer(); }
    void type(QLineEdit *e, const QString &text) const { e->setText(text); emit e->editingFinished(); }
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
void type(const Bench &b, QLineEdit *e, const QString &text) { b.type(e, text); }
QString span(Kind k, const char *text) { return QString::number(int(k)) + u':' + QLatin1String(text) + u'|'; }

} // namespace

class TstIdeUi {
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
        IdeWindow w;
        w.show();
        UPDRAFT_COMPARE(w.problemCount()->text(), QString("No problems"));
        REQUIRE(!w.isWindowModified());
        REQUIRE(!w.problems()->isVisible());        // nothing to list: the room is the script's
        REQUIRE(w.minimumSizeHint().height() <= 800);   // fits a laptop
        REQUIRE(w.designer()->addPageButton()->isVisible() == false);
        test::snap(&w, "ide-01-new");
    }

    void problemsAreListedAndUnderlined()
    {
        Bench b;
        QString broken = b.text();
        broken.replace("FileWrite", "FileWrte");
        b.w.edit()->setPlainText(broken);
        QElapsedTimer t;
        t.start();
        while (b.w.problems()->count() == 0 && t.elapsed() < 5000) QTest::qWait(20);   // by itself, when typing stops
        REQUIRE(b.w.problems()->count() == 1);
        REQUIRE(b.w.problems()->isVisible());
        UPDRAFT_COMPARE(b.w.problemCount()->text(), QString("1 problem"));
        REQUIRE(b.w.problems()->item(0)->text().startsWith("Line 19: "));
        const int at = broken.indexOf("FileWrte");
        REQUIRE(!b.w.edit()->problemAt(at + 1).isEmpty());
        emit b.w.problems()->itemClicked(b.w.problems()->item(0));
        UPDRAFT_COMPARE(b.w.edit()->textCursor().blockNumber() + 1, 19);
        test::snap(&b.w, "ide-03-problem");
        REQUIRE(b.w.preview() == nullptr);
        REQUIRE(b.w.message()->text().startsWith("Can't preview"));
    }

    void wordsAreCompleted()
    {
        Bench b("Product \"a\"\nVar COLOR\nSection \"S\"\n  \nSectionEnd\n");
        QTextCursor c(b.w.edit()->document()->findBlockByNumber(3));
        c.movePosition(QTextCursor::EndOfBlock);
        b.w.edit()->setTextCursor(c);
        b.w.edit()->insertPlainText("DetailPrint \"$CO");
        b.w.edit()->complete();
        UPDRAFT_COMPARE(b.w.edit()->completer()->currentCompletion(), QString("COLOR"));
        QTest::keyClick(b.w.edit()->completer()->popup(), Qt::Key_Return);
        REQUIRE(b.text().contains("DetailPrint \"$COLOR\n"));
        b.w.edit()->insertPlainText("\"\n  fil");
        b.w.edit()->complete();
        test::snap(b.w.edit()->completer()->popup(), "ide-09-completion");
        QTest::keyClick(b.w.edit()->completer()->popup(), Qt::Key_Return);
        REQUIRE(b.text().contains("$COLOR\"\n  File\n"));
    }

    // While typing nothing is picked: Return is a new line, Tab takes the first word.
    void wordsAreOfferedWhileTyping()
    {
        Bench b("Product \"a\"\nVar COLOR\nSection \"S\"\n  \nSectionEnd\n");
        QTextCursor c(b.w.edit()->document()->findBlockByNumber(3));
        c.movePosition(QTextCursor::EndOfBlock);
        b.w.edit()->setTextCursor(c);
        b.w.edit()->setFocus();
        auto *list = b.w.edit()->completer()->popup();
        const auto type = [&](const char *text) { for (const char *p = text; *p; ++p) QTest::keyClick(list->isVisible() ? static_cast<QWidget *>(list) : b.w.edit(), *p); };
        type("F");
        REQUIRE(!list->isVisible());
        type("ile");
        REQUIRE((list->isVisible() && !list->currentIndex().isValid()));
        QTest::keyClick(list, Qt::Key_Return);
        REQUIRE(!list->isVisible());
        REQUIRE(b.text().contains("  File\n  \nSectionEnd"));
        type("DetailP");
        QTest::keyClick(list, Qt::Key_Tab);
        REQUIRE_MESSAGE(b.text().contains("  DetailPrint\nSectionEnd"), b.text().toStdString().c_str());
        type(" \"$");
        REQUIRE(list->isVisible());
        type("co");
        QTest::keyClick(list, Qt::Key_Down);
        QTest::keyClick(list, Qt::Key_Return);
        REQUIRE(b.text().contains("DetailPrint \"$COLOR\nSectionEnd"));
    }

    void aFieldIsChangedInTheScript()
    {
        Bench b;
        const QString before = b.text();
        UPDRAFT_COMPARE(b.d().canvas()->rows().size(), 3);
        UPDRAFT_COMPARE(b.d().labelEdit()->text(), QString("Your name"));
        b.type(b.d().labelEdit(), "Who are you?");
        REQUIRE(b.text().contains("  Field text WHO \"Who are you?\" \"anon\" /required   ; first\n"));
        REQUIRE(b.w.isWindowModified());
        b.type(b.d().variableEdit(), "person");
        REQUIRE(b.text().contains("Var PERSON    ; who\n"));
        REQUIRE(b.text().contains("who.txt\" \"$PERSON\""));
        b.w.edit()->undo();   // one step each
        REQUIRE(b.text().contains("Var WHO    ; who\n"));
        REQUIRE(b.text().contains("Who are you?"));
        b.w.edit()->undo();
        UPDRAFT_COMPARE(b.text(), before);
        b.w.check();
        UPDRAFT_COMPARE(b.d().labelEdit()->text(), QString("Your name"));
        b.type(b.d().variableEdit(), "INSTDIR");
        REQUIRE((b.d().message()->isVisible() && b.text() == before));
        test::snap(&b.w, "ide-04-refused");
    }

    void fieldsAreAddedMovedAndRemoved()
    {
        Bench b;
        for (const char *kind : {"text", "check", "dir", "combo", "radio"}) b.d().addButton(kind)->click();
        UPDRAFT_COMPARE(b.d().canvas()->rows().size(), 8);
        UPDRAFT_COMPARE(b.w.problemCount()->text(), QString("No problems"));
        UPDRAFT_COMPARE(b.d().canvas()->picked(), 7);
        b.d().choicesEdit()->setPlainText("Red\nGreen\n\nBlue");
        b.d().commit();
        REQUIRE(b.text().contains("/options \"Red|Green|Blue\""));
        QTest::qWait(50);
        REQUIRE(!b.d().canvas()->rows().last()->visibleRegion().isEmpty());   // scrolled to
        REQUIRE(b.w.edit()->textCursor().block().text().contains("CHOICE1"));
        b.d().upButton()->click();
        UPDRAFT_COMPARE(b.d().canvas()->picked(), 6);
        UPDRAFT_COMPARE(b.d().labelEdit()->text(), QString("New choice"));
        test::snap(&b.w, "ide-02-form");
        const QPalette light = qApp->palette();
        qApp->setPalette(darkPalette());
        test::snap(&b.w, "ide-02-form-dark");
        qApp->setPalette(light);
        b.d().removeButton()->click();
        UPDRAFT_COMPARE(b.d().canvas()->rows().size(), 7);
        REQUIRE(!b.text().contains("CHOICE1"));
        UPDRAFT_COMPARE(b.w.problemCount()->text(), QString("No problems"));
    }

    // Leaving a property writes it into the script, which draws the form anew: the click that left it still counts.
    void aClickOnAnotherFieldKeepsWhatWasTyped()
    {
        Bench b;
        QTest::qWait(50);
        b.d().labelEdit()->setFocus();
        REQUIRE(b.d().labelEdit()->hasFocus());
        b.d().labelEdit()->selectAll();
        QTest::keyClicks(b.d().labelEdit(), "Nickname");
        QTest::mouseClick(b.d().canvas()->rows()[1], Qt::LeftButton);
        QTest::qWait(50);
        REQUIRE(b.text().contains("WHO \"Nickname\""));
        UPDRAFT_COMPARE(b.d().canvas()->picked(), 1);
        UPDRAFT_COMPARE(b.d().labelEdit()->text(), QString("More"));
        REQUIRE(b.d().canvas()->rows()[1]->hasFocus());
        QTest::keyClick(b.d().canvas()->rows()[1], Qt::Key_Down);
        UPDRAFT_COMPARE(b.d().canvas()->picked(), 2);
        QTest::keyClick(b.d().canvas()->rows()[2], Qt::Key_Delete);
        QTest::qWait(50);
        UPDRAFT_COMPARE(b.d().canvas()->rows().size(), 2);
        REQUIRE(!b.text().contains("DETAIL"));
    }

    void aPageIsAddedToAScriptWithoutAny()
    {
        IdeWindow w;
        w.show();
        auto *first = w.designer()->findChildren<QPushButton *>().first();
        for (auto *p : w.designer()->findChildren<QPushButton *>()) if (p->isVisible() && p->text() == "Add page") first = p;
        first->click();
        UPDRAFT_COMPARE(w.designer()->canvas()->rows().size(), 1);
        UPDRAFT_COMPARE(w.problemCount()->text(), QString("No problems"));
        emit w.designer()->titleEdit()->editingFinished();
        w.designer()->titleEdit()->setText("Your details");
        emit w.designer()->titleEdit()->editingFinished();
        REQUIRE(w.edit()->toPlainText().contains("Page custom \"options\" \"Your details\"\n"));
        w.designer()->addPageButton()->click();
        UPDRAFT_COMPARE(w.designer()->pages()->count(), 2);
        UPDRAFT_COMPARE(w.designer()->pages()->currentIndex(), 1);
        UPDRAFT_COMPARE(w.problemCount()->text(), QString("No problems"));
        w.setAskUnsaved([] { return IdeWindow::Unsaved::Discard; });
        w.close();
    }

    void thePreviewInstallsNothing()
    {
        QByteArray needy(kForm);
        needy.replace("Page welcome", "Requires command \"no-such-program-here\"\nPage welcome");
        Bench b(needy.constData());
        const QString inst = QString::fromStdString(base::Platform::homeDir()) + "/Applications/Form";
        setup_ui::SetupWindow *shown = b.w.preview();
        REQUIRE_MESSAGE(shown, qPrintable(b.w.message()->text()));
        setup_ui::SetupWizard *w = shown->wizard();
        REQUIRE(shown->window()->title().contains("nothing is installed"));
        QSignalSpy ran(w->run(), &setup_ui::SetupRun::ended);
        for (int i = 0; i < 6 && ran.isEmpty(); ++i) {
            w->next();
            if (i == 1) test::QuickLook::snapBoth(shown->window(), "ide-05-preview");
            QTest::qWait(50);
        }
        REQUIRE((!ran.isEmpty() || ran.wait(20000)));
        REQUIRE(ran.first().first().toBool());
        REQUIRE(!QFileInfo::exists(inst));
        REQUIRE(b.w.preview() != nullptr);   // again: the first one is gone
        REQUIRE(!b.w.isWindowModified());
    }

    // The page stands in a picture of the wizard: its own buttons take no part.
    void thePageLooksLikeTheWizard()
    {
        Bench b;
        UPDRAFT_COMPARE(b.d().wizard()->windowText(), QString("Form Setup"));
        REQUIRE(b.d().wizard()->isAncestorOf(b.d().canvas()));
        REQUIRE(b.d().wizard()->isAncestorOf(b.d().titleEdit()));
        REQUIRE(!b.d().wizard()->isAncestorOf(b.d().addButton("text")));
        int buttons = 0;
        for (auto *p : b.d().wizard()->findChildren<QPushButton *>()) {
            REQUIRE((p->testAttribute(Qt::WA_TransparentForMouseEvents) && p->focusPolicy() == Qt::NoFocus));
            buttons += p->text() == "Next >";
        }
        UPDRAFT_COMPARE(buttons, 1);
        QString named = b.text();
        named.replace("\"Your name\"", "\"Your name in $NAME\"").replace("Name \"Form\"", "!define APP \"Acme\"\nName \"${APP}\"");
        b.w.edit()->setPlainText(named);
        b.w.check();
        UPDRAFT_COMPARE(b.d().wizard()->windowText(), QString("Acme Setup"));
        REQUIRE(b.d().canvas()->rows().first()->accessibleName().contains("Your name in Acme"));
        UPDRAFT_COMPARE(b.d().labelEdit()->text(), QString("Your name in $NAME"));   // what is edited is the script's own
    }

    void requirementsAreWrittenIntoTheScript()
    {
        Bench b;
        auto &r = *b.w.requirements();
        b.w.tabs()->setCurrentWidget(&r);
        const QString before = b.text();
        REQUIRE(!r.versionEdit("macos")->isEnabled());
        r.systemBox("macos")->click();
        type(b, r.versionEdit("macos"), "12");
        r.systemBox("linux")->click();
        REQUIRE(b.text().contains("InstallDir \"$APPDIR/Form\"\nRequires os \"macos>=12\" linux\nVar WHO"));
        type(b, r.memoryEdit(), "4 GB");
        type(b, r.diskEdit(), "lots");
        REQUIRE(r.message()->text().contains("takes one size"));
        REQUIRE(!b.text().contains("diskspace"));
        type(b, r.diskEdit(), "500MB");
        REQUIRE(!r.message()->isVisible());
        r.add("runtime", "dotnet");
        type(b, r.rows()[0].version, "8.0");
        r.add("command", "program");
        type(b, r.rows()[1].name, "python3");
        type(b, r.rows()[1].version, "3.10");
        REQUIRE(b.text().contains("Requires memory \"4 GB\"\nRequires diskspace 500MB\nRequires runtime dotnet 8.0\nRequires command \"python3>=3.10\"\n"));
        UPDRAFT_COMPARE(b.w.problemCount()->text(), QString("No problems"));
        test::snap(&b.w, "ide-05-requirements");

        QTest::mouseClick(r.rows()[0].remove, Qt::LeftButton);
        REQUIRE(!b.text().contains("dotnet"));
        UPDRAFT_COMPARE(r.rows().size(), 1);
        QTest::mouseClick(r.rows()[0].remove, Qt::LeftButton);
        type(b, r.memoryEdit(), "");
        type(b, r.diskEdit(), "");
        r.systemBox("macos")->click();
        r.systemBox("linux")->click();
        UPDRAFT_COMPARE(b.text(), before);

        // what the form can't change is shown, and a click in the script opens the form it belongs to
        b.w.edit()->setPlainText(before + "!ifdef X\nRequires os linux\n!endif\nRequires memory ${NEED}\n");
        b.w.check();
        UPDRAFT_COMPARE(r.rows().size(), 2);
        REQUIRE(r.memoryEdit()->text().isEmpty());
        REQUIRE(!r.rows()[1].remove->isEnabled());
        b.w.edit()->goToLine(10);
        REQUIRE(b.w.tabs()->currentWidget() == b.w.designer());
        b.w.edit()->goToLine(before.count(QLatin1Char('\n')) + 2);
        REQUIRE(b.w.tabs()->currentWidget() == &r);
    }

    void thisComputerIsChecked()
    {
        const QString os = QString::fromStdString(base::Platform::currentPlatformId()).section('-', 0, 0);
        const QByteArray script = QByteArray("Product a\nName A\nVersion 1.0.0\nInstallDir \"$TEMP/updraft-never\"\nRequires os ") + os.toUtf8()
                                  + "\nRequires memory 1MB\nRequires diskspace 900000TB\nRequires check No\nSection s\nSectionEnd\nFunction No\n  Abort \"Close it first.\"\nFunctionEnd\n";
        Bench b(script.constData());
        auto &r = *b.w.requirements();
        b.w.tabs()->setCurrentWidget(&r);
        QSignalSpy checked(&r, &ide_ui::RequirementsPanel::checked);
        r.checkButton()->click();
        REQUIRE(checked.wait(20000));
        UPDRAFT_COMPARE(r.results()->count(), 4);
        REQUIRE(r.results()->item(1)->text().contains("of memory"));
        REQUIRE(r.results()->item(2)->text().contains("Not enough disk space"));
        UPDRAFT_COMPARE(r.results()->item(3)->text(), QString("Close it first."));
        test::snap(&b.w, "ide-06-checked");
        type(b, r.memoryEdit(), "2MB");
        REQUIRE(!r.results()->isVisible());   // no longer what the script says
    }

    void aBuildMakesAPackageThatInstalls()
    {
        Bench b;
        REQUIRE(QDir(b.dir.path()).mkpath("payload"));
        REQUIRE(writeFile(b.dir.filePath("payload/app.txt"), "hello"));
        QSignalSpy built(&b.w, &IdeWindow::built);
        const QString platform = QString::fromStdString(base::Platform::currentPlatformId());
        b.w.build(b.dir.filePath("payload"), platform, b.dir.path());
        REQUIRE((!built.isEmpty() || built.wait(30000)));
        const QString file = built.first().first().toString();
        REQUIRE_MESSAGE(!file.isEmpty(), qPrintable(b.w.message()->text()));
        UPDRAFT_COMPARE(QFileInfo(file).fileName(), "form-1.0.0-" + platform + ".upkg");
        test::snap(&b.w, "ide-06-built");
        setup::SetupOptions o;
        o.package = file.toStdString();
        o.sandbox = b.dir.filePath("box").toStdString();
        o.instDir = b.dir.filePath("box/inst").toStdString();
        setup::SetupSession s(o);
        std::string why;
        REQUIRE_MESSAGE(s.load(&why), why);
        UPDRAFT_COMPARE(s.program().product, std::string("form"));
        built.clear();
        b.w.build(b.dir.filePath("nowhere"), platform, b.dir.path());
        REQUIRE((!built.isEmpty() || built.wait(30000)));
        REQUIRE(built.first().first().toString().isEmpty());
        REQUIRE(b.w.message()->text().contains("folder"));
    }

    void unsavedTextIsAskedAbout()
    {
        Bench b;
        int asked = 0;
        auto answer = IdeWindow::Unsaved::Cancel;
        b.w.setAskUnsaved([&] { ++asked; return answer; });
        REQUIRE(b.w.mayReplace());
        UPDRAFT_COMPARE(asked, 0);
        b.w.edit()->appendPlainText("; more");
        REQUIRE(!b.w.close());
        REQUIRE(b.w.isVisible());
        answer = IdeWindow::Unsaved::Save;
        REQUIRE(b.w.close());
        UPDRAFT_COMPARE(asked, 2);
        REQUIRE(QString::fromUtf8(readAll(b.dir.filePath("form.uds"))).endsWith("; more"));
    }

    void lineEndingsStay()
    {
        QByteArray crlf(kForm);
        crlf.replace("\n", "\r\n");
        Bench b(crlf.constData());
        REQUIRE(b.w.saveTo(b.dir.filePath("form.uds")));
        UPDRAFT_COMPARE(readAll(b.dir.filePath("form.uds")), crlf);
    }

    void theExamplesOpen()
    {
        for (const char *name : {"integrated-app/integrated.uds", "hello-app/hello.uds"}) {
            IdeWindow w;
            UPDRAFT_COMPARE(w.openFile(QStringLiteral(UPDRAFT_EXAMPLES_DIR "/") + name), QString());
            REQUIRE_MESSAGE(!w.problemCount()->text().contains("problem ") , qPrintable(w.problemCount()->text()));
            REQUIRE(!w.isWindowModified());
            w.show();
            test::snap(&w, QStringLiteral("ide-07-") + QString(name).section('/', 0, 0));
        }
    }

    void everyControlHasAName()
    {
        Bench b;
        for (const char *kind : {"dir", "combo"}) b.d().addButton(kind)->click();
        ide_ui::BuildDialog dialog(b.dir.path(), "linux-x64", b.dir.path());
        dialog.show();
        test::snap(&dialog, "ide-08-build");
        REQUIRE(dialog.buildButton()->isEnabled());
        dialog.payloadEdit()->setPath("");
        REQUIRE(!dialog.buildButton()->isEnabled());
        for (QWidget *top : {static_cast<QWidget *>(&b.w), static_cast<QWidget *>(&dialog)})
            for (auto *w : top->findChildren<QWidget *>()) {
                const auto *button = qobject_cast<QAbstractButton *>(w);
                const bool control = qobject_cast<QLineEdit *>(w) || qobject_cast<QComboBox *>(w) || qobject_cast<QPlainTextEdit *>(w) || (qobject_cast<QAbstractItemView *>(w) && w->parentWidget() && !w->parentWidget()->inherits("QComboBoxPrivateContainer"));
                if ((!control && !button) || !w->isVisibleTo(top)) continue;
                const QString name = w->accessibleName().isEmpty() && button ? button->text() : w->accessibleName();
                REQUIRE_MESSAGE(!name.trimmed().isEmpty(), w->metaObject()->className());
            }
    }
};

UPDRAFT_CASE(TstIdeUi, theLanguageIsColoured)
UPDRAFT_CASE(TstIdeUi, aNewScriptIsAWorkingOne)
UPDRAFT_CASE(TstIdeUi, problemsAreListedAndUnderlined)
UPDRAFT_CASE(TstIdeUi, wordsAreCompleted)
UPDRAFT_CASE(TstIdeUi, wordsAreOfferedWhileTyping)
UPDRAFT_CASE(TstIdeUi, aFieldIsChangedInTheScript)
UPDRAFT_CASE(TstIdeUi, fieldsAreAddedMovedAndRemoved)
UPDRAFT_CASE(TstIdeUi, aClickOnAnotherFieldKeepsWhatWasTyped)
UPDRAFT_CASE(TstIdeUi, aPageIsAddedToAScriptWithoutAny)
UPDRAFT_CASE(TstIdeUi, thePreviewInstallsNothing)
UPDRAFT_CASE(TstIdeUi, thePageLooksLikeTheWizard)
UPDRAFT_CASE(TstIdeUi, requirementsAreWrittenIntoTheScript)
UPDRAFT_CASE(TstIdeUi, thisComputerIsChecked)
UPDRAFT_CASE(TstIdeUi, aBuildMakesAPackageThatInstalls)
UPDRAFT_CASE(TstIdeUi, unsavedTextIsAskedAbout)
UPDRAFT_CASE(TstIdeUi, lineEndingsStay)
UPDRAFT_CASE(TstIdeUi, theExamplesOpen)
UPDRAFT_CASE(TstIdeUi, everyControlHasAName)
