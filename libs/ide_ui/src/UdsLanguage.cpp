#include "updraft/ide_ui/UdsLanguage.h"

#include "LineColours.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Completion.h"
#include "updraft/uds/ScriptWords.h"

namespace updraft::ide_ui
{

using code_edit::ScriptSpan;
using View = std::u16string_view;
using State = fleet::ScriptLexState;

std::vector<ScriptSpan> UdsLanguage::line(View text, State* state) const
{
    return LineColours(text, state).read();
}

UdsLanguage::Completions UdsLanguage::complete(const QString& script, int position) const
{
    const auto found = uds::Completion::at(
        { reinterpret_cast<const char16_t*>(script.utf16()), std::size_t(script.size()) }, std::size_t(position));

    Completions completions
    {
        found.length,
        {}
    };

    for (const std::string& w : found.words)
    {
        completions.words << QString::fromStdString(w);
    }

    return completions;
}

} // namespace updraft::ide_ui
