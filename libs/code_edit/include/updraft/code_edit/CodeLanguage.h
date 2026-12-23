#pragma once
#include "updraft/code_edit/Export.h"
#include "updraft/fleet/ScriptLexer.h"

#include <QString>
#include <QStringList>

#include <string_view>
#include <vector>

namespace updraft::code_edit {

using fleet::ScriptSpan;
using fleet::ScriptToken;

// What the editor has to know about a language: how a line is coloured, what comments it out, and what goes on from what
// is typed. It only reads text.
class UPDRAFT_CODE_EDIT_EXPORT CodeLanguage {
public:
    struct Completions {
        int length = 0;       // how much before the cursor a chosen word replaces
        QStringList words;    // in the order they are offered
    };
    virtual ~CodeLanguage() = default;

    virtual QString id() const = 0;
    virtual std::vector<ScriptSpan> line(std::u16string_view text, fleet::ScriptLexState *state) const = 0;
    virtual QString lineComment() const = 0;                 // "" when it has none
    // `position` is where the cursor is in `script`, whose lines end in '\n'.
    virtual Completions complete(const QString &script, int position) const = 0;
};

// A language run-script commands are written in, from the fleet library's tables. One they don't know has no colours.
class UPDRAFT_CODE_EDIT_EXPORT ScriptLanguage : public CodeLanguage {
public:
    explicit ScriptLanguage(const QString &interpreter);
    QString id() const override { return m_id; }
    std::vector<ScriptSpan> line(std::u16string_view text, fleet::ScriptLexState *state) const override;
    QString lineComment() const override;
    Completions complete(const QString &script, int position) const override;

private:
    QString m_id;
    const fleet::ScriptLexer *m_lexer;
};

} // namespace updraft::code_edit
