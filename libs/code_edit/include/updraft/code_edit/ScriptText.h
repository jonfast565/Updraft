// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptText.h                                                                        |
// | Description: Between a script's bytes and the editor's text.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/code_edit/Export.h"
#include "updraft/script_text/ScriptLanguageDef.h"

#include <QByteArray>
#include <QString>
#include <QTextDocument>

namespace updraft::code_edit
{

// Between a script's bytes and the editor's text. The editor holds lines; the bytes say how they end. What is signed
// and what is saved both come from bytes(), so nothing changes on the way without being said.
class UPDRAFT_CODE_EDIT_EXPORT ScriptText
{
public:
    using Eol = fleet::ScriptLanguageDef::Eol;
    static constexpr qsizetype kMaxOpen =
        512 * 1024; // more than can be sent, so a long script can still be cut down here

    struct Loaded
    {
        // error: why it can't be edited here
        QString text;
        QString error;
        Eol eol = Eol::Lf;
        bool bom = false; // it had a byte order mark: saved again with it, never signed with it
        QString note;     // what is not as it was in the file
    };

    static Loaded load(const QByteArray& bytes, Eol whenNoLines);
    static QByteArray bytes(const QTextDocument& doc, Eol eol); // UTF-8, exactly what is on screen

    static QString eolName(Eol e) { return e == Eol::Crlf ? QStringLiteral("CRLF") : QStringLiteral("LF"); }

    static QString fingerprint(const QByteArray& body); // SHA-256, hexadecimal
};

} // namespace updraft::code_edit
