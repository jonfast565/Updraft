#include "updraft/uds/Diagnostic.h"

namespace updraft::uds
{

std::string Diagnostic::toString() const
{
    std::string text = file + ":" + std::to_string(line) + ":" + std::to_string(col > 0 ? col : 1) + ": " +
                       (severity == Severity::Error ? "error" : "warning") + ": " + message;

    for (const std::string& f : includedFrom)
    {
        text += "\n  included from " + f;
    }

    return text;
}

} // namespace updraft::uds
