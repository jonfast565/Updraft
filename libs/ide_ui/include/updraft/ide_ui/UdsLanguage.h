// +--------------------------------------------------------------------------------------------------+
// | File:        UdsLanguage.h                                                                       |
// | Description: Updraft's installer scripts, for the editor: colours from the compiler's own word   |
// |              lists, completion from uds::Completion.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/code_edit/CodeLanguage.h"
#include "updraft/ide_ui/Export.h"

namespace updraft::ide_ui
{

// Updraft's installer scripts, for the editor: colours from the compiler's own word lists, completion from
// uds::Completion.
class UPDRAFT_IDE_UI_EXPORT UdsLanguage : public code_edit::CodeLanguage
{
public:
    QString id() const override { return QStringLiteral("uds"); }

    std::vector<code_edit::ScriptSpan> line(std::u16string_view text, fleet::ScriptLexState* state) const override;

    QString lineComment() const override { return QStringLiteral(";"); }

    Completions complete(const QString& script, int position) const override;
};

} // namespace updraft::ide_ui
