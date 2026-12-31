// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptLanguage.h                                                                    |
// | Description: A language run-script commands are written in, from the fleet library's tables.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/code_edit/CodeLanguage.h"
#include "updraft/code_edit/Export.h"
#include "updraft/script_text/ScriptLexer.h"
#include "updraft/script_text/ScriptLexState.h"
#include "updraft/script_text/ScriptSpan.h"
#include "updraft/script_text/ScriptToken.h"

#include <QSet>
#include <QString>

#include <string>
#include <string_view>
#include <vector>

namespace updraft::code_edit
{

using fleet::ScriptSpan;
using fleet::ScriptToken;

// A language run-script commands are written in, from the fleet library's tables. One they don't know has no colours.
class UPDRAFT_CODE_EDIT_EXPORT ScriptLanguage : public CodeLanguage
{
public:
    explicit ScriptLanguage(const QString& interpreter);

    QString id() const override { return m_id; }

    std::vector<ScriptSpan> line(std::u16string_view text, fleet::ScriptLexState* state) const override;
    QString lineComment() const override;
    Completions complete(const QString& script, int position) const override;

private:
    static void addWords(const std::vector<std::string>& list, QSet<QString>* words);

    QString m_id;
    const fleet::ScriptLexer* m_lexer;
};

} // namespace updraft::code_edit
