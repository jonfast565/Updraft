// The macro as a form: every field checked by the rules a macro file is read with, a list that can be put in order, a key
// recorded by pressing it, and files in and out.
#include "../support/QuickLook.h"

#include "updraft/base/Fs.h"
#include "updraft/fleet_ui/KeyRecorder.h"
#include "updraft/fleet_ui/MacroForm.h"

#include "Test.h"

#include <QTemporaryDir>

using namespace updraft;
using fleet::Macro;
using fleet_ui::MacroForm;
using test::QuickLook;

namespace
{

const std::string kAll =
    R"({"name":"Everything","display":1,"repeat":2,"steps":[{"move":[0.12345678,0.42],"ms":200},{"click":"right","count":2},{"wait":500},{"key":"ctrl+shift+p"},
  {"text":"licence"},{"press":"shift"},{"scroll":[0,-3]},{"release":"shift"},{"drag":[[0.2,0.2],[0.6,0.6]],"ms":400}]})";

Macro parsed(const std::string& json)
{
    std::string why;
    const auto m = Macro::parse(json, &why);
    REQUIRE_MESSAGE(m, why);
    return *m;
}

std::string text(const Macro& m)
{
    return Macro::toJson(m).dump();
}

struct Form : MacroForm
{
    using MacroForm::MacroForm;

    QString cell(int row, const char* role) { return steps()->rows()[row].value(QLatin1String(role)).toString(); }

    void choose(int row) { setChosen(cell(row, "key")); }

    QString problemOf(const char* field)
    {
        const int row = numbers()->rowOf(QLatin1String(field));
        return row < 0 ? QStringLiteral("(no such field)") : numbers()->rows()[row].value("problem").toString();
    }

    QStringList fields()
    {
        QStringList out;

        for (const auto& r : numbers()->rows())
        {
            out << r.value("key").toString();
        }

        return out;
    }
};

} // namespace

class TstMacroForm
{
public:
    // What was not edited comes out as it went in, to the last digit.
    void everyStepComesBack()
    {
        Form f;
        f.load(parsed(kAll));
        UPDRAFT_COMPARE(f.whyNot(), QString());
        UPDRAFT_COMPARE(text(*f.macro()), text(parsed(kAll)));

        for (int i = 0; i < f.steps()->count(); ++i)
        {
            f.choose(i);
        }

        UPDRAFT_COMPARE(text(*f.macro()), text(parsed(kAll)));
        UPDRAFT_COMPARE(f.cell(0, "words"), QString("12.35 %, 42 % in 200 ms"));
        UPDRAFT_COMPARE(f.cell(3, "words"), QString("Ctrl+Shift+P"));
        REQUIRE(f.length().startsWith("9 steps, "));
    }

    void eachKindHasOnlyItsOwnFields()
    {
        Form f;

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
            f.add(kind);
            UPDRAFT_COMPARE(f.kind(), kind);
            UPDRAFT_COMPARE(f.fields(), want[kind]);
        }

        UPDRAFT_COMPARE(f.steps()->count(), 9);
    }

    void aFieldSaysWhatIsWrongAsItIsEdited()
    {
        Form f;
        UPDRAFT_COMPARE(f.whyNot(), QString("Add a step, or record some."));
        f.add(MacroForm::Move);
        UPDRAFT_COMPARE(f.whyNot(), QString("Give the macro a name."));
        f.setName("Open");
        UPDRAFT_COMPARE(f.whyNot(), QString());

        for (const char* bad : { "", "x", "101", "-1", "nan" })
        {
            f.setNumber("x", bad);
            UPDRAFT_COMPARE(f.problemOf("x"), QString("0 to 100."));
            REQUIRE((!f.macro() && !f.cell(0, "problem").isEmpty()));
            UPDRAFT_COMPARE(f.whyNot(), QString("Step 1 is not right yet."));
        }

        f.setNumber("x", "12."); // on the way to 12.5: left as it was typed
        UPDRAFT_COMPARE(f.numbers()->rows()[0].value("text").toString(), QString("12."));
        f.setNumber("x", "12,5");
        UPDRAFT_COMPARE(f.macro()->steps[0].x, 0.125);
        f.setNumber("ms", "60001");
        UPDRAFT_COMPARE(f.problemOf("ms"), QString("0 to 60000."));
        f.setNumber("ms", "1.5");
        REQUIRE(!f.problemOf("ms").isEmpty());
        f.setNumber("ms", "60000");
        UPDRAFT_COMPARE(f.whyNot(), QString());
        f.setDisplay("16");
        REQUIRE((!f.displayProblem().isEmpty() && !f.macro()));
        f.setDisplay("0");
        f.setRepeat("11"); // each field is right, but all of it takes too long
        REQUIRE((f.repeatProblem().isEmpty() && !f.whyNot().isEmpty() && !f.macro()));
        f.setRepeat("1");
        f.setName(QString(81, 'x'));
        REQUIRE((!f.nameProblem().isEmpty() && !f.macro()));
    }

    void keysAndText()
    {
        Form f;
        f.setName("Keys");
        f.add(MacroForm::Key);
        UPDRAFT_COMPARE(f.keyProblem(), QString("Choose a key."));
        f.setKey(int(MacroForm::keys().indexOf("S")));
        f.toggleModifier(0);
        UPDRAFT_COMPARE(f.keyText(), QString("Ctrl+S"));
        UPDRAFT_COMPARE(f.held(), QList<int>{ 0 });
        f.record("ctrl+shift+p");
        UPDRAFT_COMPARE(f.keyText(), QString("Ctrl+Shift+P"));
        UPDRAFT_COMPARE(f.whyNot(), QString());
        f.add(MacroForm::Text);
        REQUIRE(!f.textProblem().isEmpty());
        f.setText("licence");
        REQUIRE((f.textProblem().isEmpty() && f.macro()));
        f.setText(QString(2001, 'x'));
        REQUIRE((!f.textProblem().isEmpty() && !f.macro()));
        f.remove();
        f.add(MacroForm::Press);
        f.record("ctrl+shift"); // a key by itself, whatever else was down
        UPDRAFT_COMPARE(f.keyText(), QString("Shift"));
        REQUIRE_MESSAGE(f.cell(1, "problem").contains("never released"), qPrintable(f.cell(1, "problem")));
        REQUIRE(f.whyNot().startsWith("Step 2: "));
        f.add(MacroForm::Release);
        f.record("shift");
        UPDRAFT_COMPARE(f.whyNot(), QString());
        f.move(-1); // let go before it is pressed
        REQUIRE(!f.whyNot().isEmpty());
    }

    void theListIsPutInOrder()
    {
        Form f;
        f.load(parsed(R"({"name":"m","steps":[{"wait":1},{"wait":2},{"wait":3}]})"));
        const auto order = [&]
        {
            QString out;

            for (int i = 0; i < f.steps()->count(); ++i)
            {
                out += f.cell(i, "words").at(0);
            }

            return out;
        };

        f.choose(2);
        REQUIRE((f.last() && !f.first()));
        f.move(-1);
        f.move(-1);
        f.move(-1); // no further
        UPDRAFT_COMPARE(order(), QString("312"));
        REQUIRE(f.first());
        f.add(MacroForm::Wait); // after the chosen one, and chosen
        UPDRAFT_COMPARE(order(), QString("3512"));
        f.remove();
        UPDRAFT_COMPARE(order(), QString("312"));
        UPDRAFT_COMPARE(f.chosen(), f.cell(1, "key"));
        f.remove();
        f.remove();
        f.remove();
        f.remove();
        REQUIRE((f.steps()->count() == 0 && f.kind() == -1));
    }

    void filesComeInAndGoOut()
    {
        QTemporaryDir dir;
        const QString good = dir.filePath("good.json"), bad = dir.filePath("bad.json");
        QString next = good, offered;
        Form f;
        f.setPick(
            [&](bool save, const QString& name)
            {
                if (save)
                {
                    offered = name;
                }

                return next;
            });
        f.load(parsed(kAll));
        f.save();
        UPDRAFT_COMPARE(offered, QString("Everything.json"));
        Form g;
        g.setPick(
            [&](bool, const QString&)
            {
                return next;
            });
        g.open();
        UPDRAFT_COMPARE(text(*g.macro()), text(parsed(kAll)));
        REQUIRE(base::Fs::writeFileAtomic(bad.toStdString(), R"({"name":"m","steps":[{"wait":-1}]})"));
        next = bad;
        g.open();
        REQUIRE_MESSAGE(g.problem().startsWith("That file can't be used: step 1: "), qPrintable(g.problem()));
        UPDRAFT_COMPARE(text(*g.macro()), text(parsed(kAll))); // what was there stays
        next.clear();
        g.open();
        UPDRAFT_COMPARE(g.steps()->count(), 9);
    }

    void aCombinationIsHeardByPressingIt()
    {
        QQuickWindow w;
        fleet_ui::KeyRecorder rec(w.contentItem());
        QStringList heard;
        QObject::connect(&rec, &fleet_ui::KeyRecorder::heard,
                         [&](const QString& c)
                         {
                             heard << c;
                         });
        w.show();
        w.requestActivate();
        UPDRAFT_TRY(w.isActive(), 5000);
        QTest::keyClick(&w, Qt::Key_A);
        REQUIRE(heard.isEmpty());
        rec.setListening(true);
        QTest::keyPress(&w, Qt::Key_Shift, Qt::ShiftModifier);
        QTest::keyClick(&w, Qt::Key_P, Qt::ShiftModifier);
        UPDRAFT_COMPARE(heard, QStringList{ "shift+p" });
        REQUIRE(!rec.listening());
        rec.setListening(true);
        QTest::keyPress(&w, Qt::Key_Alt, Qt::AltModifier);
        QTest::keyRelease(&w, Qt::Key_Alt);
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
