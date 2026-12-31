// The macro as a form: every field checked by the rules a macro file is read with, a list that can be put in order, a
// key recorded by pressing it, and files in and out.
#include "../support/QuickLook.h"
#include "Form.h"
#include "support/Test.h"
#include "support/Wait.h"
#include "updraft/base/Fs.h"
#include "updraft/fleet_forms/MacroForm.h"
#include "updraft/session_ui/KeyRecorder.h"

#include <QTemporaryDir>

using namespace updraft;
using fleet::Macro;
using fleet_ui::MacroForm;

namespace
{

const std::string kAll =
    R"({"name":"Everything","display":1,"repeat":2,"steps":[{"move":[0.12345678,0.42],"ms":200},{"click":"right","count":2},{"wait":500},{"key":"ctrl+shift+p"},
  {"text":"licence"},{"press":"shift"},{"scroll":[0,-3]},{"release":"shift"},{"drag":[[0.2,0.2],[0.6,0.6]],"ms":400}]})";

Macro parsed(const std::string& json)
{
    std::string why;
    const auto macro = Macro::parse(json, &why);

    REQUIRE_MESSAGE(macro, why);
    return *macro;
}

std::string text(const Macro& m)
{
    return Macro::toJson(m).dump();
}

}

class TstMacroForm
{
public:
    // What was not edited comes out as it went in, to the last digit.
    void everyStepComesBack()
    {
        Form form;

        form.load(parsed(kAll));
        UPDRAFT_COMPARE(form.whyNot(), QString());
        UPDRAFT_COMPARE(text(*form.macro()), text(parsed(kAll)));

        for (int i = 0; i < form.steps()->count(); ++i)
        {
            form.choose(i);
        }

        UPDRAFT_COMPARE(text(*form.macro()), text(parsed(kAll)));
        UPDRAFT_COMPARE(form.cell(0, "words"), QString("12.35 %, 42 % in 200 ms"));
        UPDRAFT_COMPARE(form.cell(3, "words"), QString("Ctrl+Shift+P"));
        REQUIRE(form.length().startsWith("9 steps, "));
    }

    void eachKindHasOnlyItsOwnFields()
    {
        Form form;

        const QList<QStringList> want
        {
            {
                "x",
                "y",
                "ms"
            },
            {
                "count"
            },
            {
                "ms"
            },
            {},
            {},
            {},
            {},
            {
                "dx",
                "dy"
            },
            {
                "x",
                "y",
                "toX",
                "toY",
                "ms"
            }
        };

        for (int kind = MacroForm::Move; kind <= MacroForm::Drag; ++kind)
        {
            form.add(kind);
            UPDRAFT_COMPARE(form.kind(), kind);
            UPDRAFT_COMPARE(form.fields(), want[kind]);
        }

        UPDRAFT_COMPARE(form.steps()->count(), 9);
    }

    void aFieldSaysWhatIsWrongAsItIsEdited()
    {
        Form form;

        UPDRAFT_COMPARE(form.whyNot(), QString("Add a step, or record some."));
        form.add(MacroForm::Move);
        UPDRAFT_COMPARE(form.whyNot(), QString("Give the macro a name."));
        form.setName("Open");
        UPDRAFT_COMPARE(form.whyNot(), QString());

        for (const char* bad : { "", "x", "101", "-1", "nan" })
        {
            form.setNumber("x", bad);
            UPDRAFT_COMPARE(form.problemOf("x"), QString("0 to 100."));
            REQUIRE((!form.macro() && !form.cell(0, "problem").isEmpty()));
            UPDRAFT_COMPARE(form.whyNot(), QString("Step 1 is not right yet."));
        }

        form.setNumber("x", "12."); // on the way to 12.5: left as it was typed
        UPDRAFT_COMPARE(form.numbers()->rows()[0].value("text").toString(), QString("12."));
        form.setNumber("x", "12,5");
        UPDRAFT_COMPARE(form.macro()->steps[0].x, 0.125);
        form.setNumber("ms", "60001");
        UPDRAFT_COMPARE(form.problemOf("ms"), QString("0 to 60000."));
        form.setNumber("ms", "1.5");
        REQUIRE(!form.problemOf("ms").isEmpty());
        form.setNumber("ms", "60000");
        UPDRAFT_COMPARE(form.whyNot(), QString());
        form.setDisplay("16");
        REQUIRE((!form.displayProblem().isEmpty() && !form.macro()));
        form.setDisplay("0");
        form.setRepeat("11"); // each field is right, but all of it takes too long
        REQUIRE((form.repeatProblem().isEmpty() && !form.whyNot().isEmpty() && !form.macro()));
        form.setRepeat("1");
        form.setName(QString(81, 'x'));
        REQUIRE((!form.nameProblem().isEmpty() && !form.macro()));
    }

    void keysAndText()
    {
        Form form;

        form.setName("Keys");
        form.add(MacroForm::Key);
        UPDRAFT_COMPARE(form.keyProblem(), QString("Choose a key."));
        form.setKey(int(MacroForm::keys().indexOf("S")));
        form.toggleModifier(0);
        UPDRAFT_COMPARE(form.keyText(), QString("Ctrl+S"));
        UPDRAFT_COMPARE(form.held(), QList<int>{ 0 });
        form.record("ctrl+shift+p");
        UPDRAFT_COMPARE(form.keyText(), QString("Ctrl+Shift+P"));
        UPDRAFT_COMPARE(form.whyNot(), QString());
        form.add(MacroForm::Text);
        REQUIRE(!form.textProblem().isEmpty());
        form.setText("licence");
        REQUIRE((form.textProblem().isEmpty() && form.macro()));
        form.setText(QString(2001, 'x'));
        REQUIRE((!form.textProblem().isEmpty() && !form.macro()));
        form.remove();
        form.add(MacroForm::Press);
        form.record("ctrl+shift"); // a key by itself, whatever else was down
        UPDRAFT_COMPARE(form.keyText(), QString("Shift"));
        REQUIRE_MESSAGE(form.cell(1, "problem").contains("never released"), qPrintable(form.cell(1, "problem")));
        REQUIRE(form.whyNot().startsWith("Step 2: "));
        form.add(MacroForm::Release);
        form.record("shift");
        UPDRAFT_COMPARE(form.whyNot(), QString());
        form.move(-1); // let go before it is pressed
        REQUIRE(!form.whyNot().isEmpty());
    }

    void theListIsPutInOrder()
    {
        Form form;

        form.load(parsed(R"({"name":"m","steps":[{"wait":1},{"wait":2},{"wait":3}]})"));

        const auto order = [&]
        {
            QString out;

            for (int i = 0; i < form.steps()->count(); ++i)
            {
                out += form.cell(i, "words").at(0);
            }

            return out;
        };

        form.choose(2);
        REQUIRE((form.last() && !form.first()));
        form.move(-1);
        form.move(-1);
        form.move(-1); // no further
        UPDRAFT_COMPARE(order(), QString("312"));
        REQUIRE(form.first());
        form.add(MacroForm::Wait); // after the chosen one, and chosen
        UPDRAFT_COMPARE(order(), QString("3512"));
        form.remove();
        UPDRAFT_COMPARE(order(), QString("312"));
        UPDRAFT_COMPARE(form.chosen(), form.cell(1, "key"));
        form.remove();
        form.remove();
        form.remove();
        form.remove();
        REQUIRE((form.steps()->count() == 0 && form.kind() == -1));
    }

    void filesComeInAndGoOut()
    {
        QTemporaryDir dir;
        const QString good = dir.filePath("good.json");
        const QString bad = dir.filePath("bad.json");
        QString next = good;
        QString offered;
        Form form;

        const auto pick = [&](bool save, const QString& name)
        {
            if (save)
            {
                offered = name;
            }

            return next;
        };

        form.setPick(pick);
        form.load(parsed(kAll));
        form.save();
        UPDRAFT_COMPARE(offered, QString("Everything.json"));

        Form otherForm;

        const auto pickNext = [&](bool, const QString&)
        {
            return next;
        };

        otherForm.setPick(pickNext);
        otherForm.open();
        UPDRAFT_COMPARE(text(*otherForm.macro()), text(parsed(kAll)));
        REQUIRE(base::Fs::writeFileAtomic(bad.toStdString(), R"({"name":"m","steps":[{"wait":-1}]})"));
        next = bad;
        otherForm.open();
        REQUIRE_MESSAGE(otherForm.problem().startsWith("That file can't be used: step 1: "),
                        qPrintable(otherForm.problem()));
        UPDRAFT_COMPARE(text(*otherForm.macro()), text(parsed(kAll))); // what was there stays
        next.clear();
        otherForm.open();
        UPDRAFT_COMPARE(otherForm.steps()->count(), 9);
    }

    void aCombinationIsHeardByPressingIt()
    {
        QQuickWindow window;
        fleet_ui::KeyRecorder rec(window.contentItem());
        QStringList heard;

        const auto onHeard = [&](const QString& c)
        {
            heard << c;
        };

        QObject::connect(&rec, &fleet_ui::KeyRecorder::heard, onHeard);
        window.show();
        window.requestActivate();
        UPDRAFT_TRY(window.isActive(), 5000);
        QTest::keyClick(&window, Qt::Key_A);
        REQUIRE(heard.isEmpty());
        rec.setListening(true);
        QTest::keyPress(&window, Qt::Key_Shift, Qt::ShiftModifier);
        QTest::keyClick(&window, Qt::Key_P, Qt::ShiftModifier);
        UPDRAFT_COMPARE(heard, QStringList{ "shift+p" });
        REQUIRE(!rec.listening());
        rec.setListening(true);
        QTest::keyPress(&window, Qt::Key_Alt, Qt::AltModifier);
        QTest::keyRelease(&window, Qt::Key_Alt);
        UPDRAFT_COMPARE(heard.last(), QString("alt"));

        for (const QString& c : heard)
        {
            REQUIRE(fleet::KeyCombo::parse(c.toStdString()));
        }
    }
};

UPDRAFT_CASE(TstMacroForm, everyStepComesBack)
UPDRAFT_CASE(TstMacroForm, eachKindHasOnlyItsOwnFields)
UPDRAFT_CASE(TstMacroForm, aFieldSaysWhatIsWrongAsItIsEdited)
UPDRAFT_CASE(TstMacroForm, keysAndText)
UPDRAFT_CASE(TstMacroForm, theListIsPutInOrder)
UPDRAFT_CASE(TstMacroForm, filesComeInAndGoOut)
UPDRAFT_CASE(TstMacroForm, aCombinationIsHeardByPressingIt)
