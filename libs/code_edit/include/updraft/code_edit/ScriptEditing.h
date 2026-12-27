// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptEditing.h                                                                     |
// | Description: What editing a script means, on its document and a cursor in it, whatever window    |
// |              shows them.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/code_edit/CodeLanguage.h"
#include "updraft/code_edit/Export.h"

#include <QString>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

#include <functional>

namespace updraft::code_edit
{

// What editing a script means, on its document and a cursor in it, whatever window shows them. A change is one step to
// undo.
class UPDRAFT_CODE_EDIT_EXPORT ScriptEditing
{
public:
    struct Indent
    {
        int width = 4;
        bool tabs = false;

        QString text() const { return tabs ? QStringLiteral("\t") : QString(width, u' '); }
    };

    static void indent(const QTextCursor& chosen, const Indent& by);
    static void unindent(const QTextCursor& chosen, const Indent& by);
    static void tab(QTextCursor& c, const Indent& by); // to the next stop, or the chosen lines further in
    static void toggleComment(const QTextCursor& chosen, const CodeLanguage* language);
    static void newLine(QTextCursor& c);                                         // as far in as the line it follows
    static int matchingBracket(const QTextDocument& doc, int position);          // of the bracket there; -1 without one
    static std::pair<int, int> bracketsAt(const QTextDocument& doc, int cursor); // beside the cursor; -1, -1 without

    // The next (or previous) place of `what`, going round at the end; null when there is none.
    static QTextCursor find(const QTextDocument& doc, QTextCursor from, const QString& what, bool backwards,
                            bool matchCase, bool fromHere);
    static int count(const QTextDocument& doc, const QString& what, bool matchCase);
    static int replaceAll(QTextCursor edit, const QString& what, const QString& with, bool matchCase);

private:
    // From one bracket on to the one that closes or opens it.
    struct BracketSearch
    {
        QChar own;
        QChar other;
        int direction = 0;
        int depth = 0;
    };

    static bool isCode(const QTextBlock& line, int column);
    static int matchInLine(const QTextBlock& line, int from, BracketSearch* search); // its column; -1 = goes on
    static void forLines(const QTextCursor& chosen, const std::function<void(QTextCursor& line)>& change);
    static QChar partner(QChar c, int* direction);
};

} // namespace updraft::code_edit
