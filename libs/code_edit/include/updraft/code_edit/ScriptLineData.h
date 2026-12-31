// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptLineData.h                                                                    |
// | Description: What the highlighter knows about one line: how it was split, and what the next line |
// |              starts inside of.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/code_edit/CodeLanguage.h"
#include "updraft/code_edit/Export.h"
#include "updraft/code_edit/ScriptLanguage.h"
#include "updraft/script_text/ScriptLexState.h"

#include <QTextBlockUserData>

namespace updraft::code_edit
{

// What the highlighter knows about one line: how it was split, and what the next line starts inside of.
class ScriptLineData : public QTextBlockUserData
{
public:
    fleet::ScriptLexState after;
    std::vector<ScriptSpan> spans;
    ScriptToken at(int column) const;
};

} // namespace updraft::code_edit
