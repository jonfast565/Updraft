// +--------------------------------------------------------------------------------------------------+
// | File:        Toy.h                                                                               |
// | Description: Three words, whatever is around them.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/code_edit/CodeLanguage.h"
#include "updraft/code_edit/ScriptLanguage.h"

#include <QTextBlock>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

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

    Completions complete(const QString& script, int position) const override;
};
