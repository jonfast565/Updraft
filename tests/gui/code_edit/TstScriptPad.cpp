// What the Quick script editor offers a language of its own: words while typing, problems where they are, find and
// replace. Its keys, brackets and colours: tst_quick_text. UPDRAFT_SCREENSHOTS=<dir> saves pictures.
#include "../support/QuickLook.h"
#include "Editor.h"
#include "support/Test.h"

#include <QMetaObject>
#include <QTextBlock>

using namespace updraft;
using test::QuickLook;

class TstScriptPad
{
public:
    void wordsAreOfferedWhileTyping()
    {
        Editor editor;

        editor.type("al");
        REQUIRE(editor.doc->words().isEmpty()); // only where it is asked for
        editor.doc->setText({});
        editor.doc->setSuggests(true);
        editor.type("a");
        REQUIRE(editor.doc->words().isEmpty());
        editor.type("l");
        UPDRAFT_COMPARE(editor.doc->words(), QStringList({ "alpha", "alps" }));
        UPDRAFT_COMPARE(editor.doc->choice(), -1);
        QuickLook::snapBoth(editor.window.get(), "pad-words");
        editor.key(Qt::Key_Return); // nothing is picked: a new line
        UPDRAFT_COMPARE(editor.text(), QString("al\n"));
        REQUIRE(editor.doc->words().isEmpty());
        editor.type("al");
        editor.key(Qt::Key_Tab); // the first
        UPDRAFT_COMPARE(editor.text(), QString("al\nalpha"));
        editor.type(" al");
        editor.key(Qt::Key_Down);
        editor.key(Qt::Key_Down);
        editor.key(Qt::Key_Return);
        UPDRAFT_COMPARE(editor.text(), QString("al\nalpha alps"));
        editor.type(" be");
        editor.key(Qt::Key_Escape);
        REQUIRE(editor.doc->words().isEmpty());
        editor.type(" $");
        UPDRAFT_COMPARE(editor.doc->words().size(), 3); // a sign that starts something
    }

    void problemsAreWhereTheyAre()
    {
        Editor editor("one 'two three' four\n  five six  \n");

        editor.doc->setProblems(
            { { 1, 5, "a", true }, { 2, 0, "b", false }, { 1, 5, "c", true }, { 9, 1, "gone", true } });
        UPDRAFT_COMPARE(editor.doc->marks().size(), 3);
        UPDRAFT_COMPARE(editor.doc->marks()[0].where.selectedText(), QString("'two three'"));
        UPDRAFT_COMPARE(editor.doc->marks()[1].where.selectedText(), QString("five six"));
        UPDRAFT_COMPARE(editor.doc->problemAt(6), QString("a\nc"));
        UPDRAFT_COMPARE(editor.doc->problemAt(1), QString());
        editor.type("xx "); // they stay with their text
        UPDRAFT_COMPARE(editor.doc->problemAt(9), QString("a\nc"));

        const QRectF at = [&]
        {
            QRectF r;

            QMetaObject::invokeMethod(editor.area, "positionToRectangle", qReturnArg(r), 9);
            return r;
        }();

        QTest::mouseMove(editor.window.get(), editor.area->mapToScene(at.center()).toPoint());
        UPDRAFT_TRY(QuickLook::item(editor.window.get(), "script")->isVisible() &&
                        editor.window->findChild<QObject*>("problemTip")->property("visible").toBool(),
                    3000);
        QuickLook::snapBoth(editor.window.get(), "pad-problems");
    }
};

UPDRAFT_CASE(TstScriptPad, wordsAreOfferedWhileTyping)
UPDRAFT_CASE(TstScriptPad, problemsAreWhereTheyAre)
