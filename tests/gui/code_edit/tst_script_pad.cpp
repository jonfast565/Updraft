// What the Quick script editor offers a language of its own: words while typing, problems where they are, find and replace.
// Its keys, brackets and colours: tst_quick_text. UPDRAFT_SCREENSHOTS=<dir> saves pictures.
#include "../support/QuickLook.h"
#include "updraft/code_edit/ScriptDocument.h"

#include <QTextBlock>

using namespace updraft;
using code_edit::ScriptDocument;
using test::QuickLook;

namespace
{

// Three words, whatever is around them.
class Toy : public code_edit::CodeLanguage
{
public:
    QString id() const override { return "toy"; }

    std::vector<code_edit::ScriptSpan> line(std::u16string_view text, fleet::ScriptLexState*) const override
    {
        return text.starts_with(u";")
                   ? std::vector<code_edit::ScriptSpan>{ { 0, int(text.size()), code_edit::ScriptToken::Comment } }
                   : std::vector<code_edit::ScriptSpan>();
    }

    QString lineComment() const override { return ";"; }

    Completions complete(const QString& script, int position) const override
    {
        int from = position;

        while (from > 0 && script[from - 1].isLetter())
        {
            --from;
        }

        const QString typed = script.mid(from, position - from);

        Completions c
        {
            int(typed.size()),
            {}
        };

        for (const char* w : { "alpha", "alps", "beta" })
        {
            if (QString(w).startsWith(typed))
            {
                c.words << w;
            }
        }

        return c;
    }
};

struct Editor
{
    std::unique_ptr<QQuickWindow> window = QuickLook::stage("Updraft.Code", "ScriptPad", { 640, 300 });
    QQuickItem* area = QuickLook::item(window.get(), "script");
    ScriptDocument* doc = window->contentItem()->findChild<ScriptDocument*>();

    explicit Editor(const QString& text = {})
    {
        REQUIRE((area && doc));
        doc->setLanguage(std::make_shared<Toy>());
        doc->setText(text);
    }

    QString text() const { return doc->document()->toPlainText(); }

    void key(int k, Qt::KeyboardModifiers m = {}) const { QTest::keyClick(window.get(), Qt::Key(k), m); }

    void type(const char* s) const
    {
        for (; *s; ++s)
        {
            QTest::keyClick(window.get(), *s);
        }
    }
};

} // namespace

class TstScriptPad
{
public:
    void wordsAreOfferedWhileTyping()
    {
        Editor e;
        e.type("al");
        REQUIRE(e.doc->words().isEmpty()); // only where it is asked for
        e.doc->setText({});
        e.doc->setSuggests(true);
        e.type("a");
        REQUIRE(e.doc->words().isEmpty());
        e.type("l");
        UPDRAFT_COMPARE(e.doc->words(), QStringList({ "alpha", "alps" }));
        UPDRAFT_COMPARE(e.doc->choice(), -1);
        QuickLook::snapBoth(e.window.get(), "pad-words");
        e.key(Qt::Key_Return); // nothing is picked: a new line
        UPDRAFT_COMPARE(e.text(), QString("al\n"));
        REQUIRE(e.doc->words().isEmpty());
        e.type("al");
        e.key(Qt::Key_Tab); // the first
        UPDRAFT_COMPARE(e.text(), QString("al\nalpha"));
        e.type(" al");
        e.key(Qt::Key_Down);
        e.key(Qt::Key_Down);
        e.key(Qt::Key_Return);
        UPDRAFT_COMPARE(e.text(), QString("al\nalpha alps"));
        e.type(" be");
        e.key(Qt::Key_Escape);
        REQUIRE(e.doc->words().isEmpty());
        e.type(" $");
        UPDRAFT_COMPARE(e.doc->words().size(), 3); // a sign that starts something
    }

    void problemsAreWhereTheyAre()
    {
        Editor e("one 'two three' four\n  five six  \n");
        e.doc->setProblems({ { 1, 5, "a", true }, { 2, 0, "b", false }, { 1, 5, "c", true }, { 9, 1, "gone", true } });
        UPDRAFT_COMPARE(e.doc->marks().size(), 3);
        UPDRAFT_COMPARE(e.doc->marks()[0].where.selectedText(), QString("'two three'"));
        UPDRAFT_COMPARE(e.doc->marks()[1].where.selectedText(), QString("five six"));
        UPDRAFT_COMPARE(e.doc->problemAt(6), QString("a\nc"));
        UPDRAFT_COMPARE(e.doc->problemAt(1), QString());
        e.type("xx "); // they stay with their text
        UPDRAFT_COMPARE(e.doc->problemAt(9), QString("a\nc"));
        const QRectF at = [&]
        {
            QRectF r;
            QMetaObject::invokeMethod(e.area, "positionToRectangle", qReturnArg(r), 9);
            return r;
        }();
        QTest::mouseMove(e.window.get(), e.area->mapToScene(at.center()).toPoint());
        UPDRAFT_TRY(QuickLook::item(e.window.get(), "script")->isVisible() &&
                        e.window->findChild<QObject*>("problemTip")->property("visible").toBool(),
                    3000);
        QuickLook::snapBoth(e.window.get(), "pad-problems");
    }
};

UPDRAFT_CASE(TstScriptPad, wordsAreOfferedWhileTyping)
UPDRAFT_CASE(TstScriptPad, problemsAreWhereTheyAre)
