// +--------------------------------------------------------------------------------------------------+
// | File:        CodeLanguage.h                                                                      |
// | Description: What the editor has to know about a language: how a line is coloured, what comments |
// |              it out, and what goes on from what is typed.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/code_edit/Export.h"
#include "updraft/script_text/ScriptLexState.h"
#include "updraft/script_text/ScriptSpan.h"

#include <QString>
#include <QStringList>

#include <string_view>
#include <vector>

namespace updraft::code_edit
{

using fleet::ScriptSpan;

// What the editor has to know about a language: how a line is coloured, what comments it out, and what goes on from
// what is typed. It only reads text.
class UPDRAFT_CODE_EDIT_EXPORT CodeLanguage
{
public:
    struct Completions
    {
        int length = 0;    // how much before the cursor a chosen word replaces
        QStringList words; // in the order they are offered
    };

    virtual ~CodeLanguage() = default;

    virtual QString id() const = 0;
    virtual std::vector<ScriptSpan> line(std::u16string_view text, fleet::ScriptLexState* state) const = 0;
    virtual QString lineComment() const = 0; // "" when it has none
    // `position` is where the cursor is in `script`, whose lines end in '\n'.
    virtual Completions complete(const QString& script, int position) const = 0;
};

} // namespace updraft::code_edit
