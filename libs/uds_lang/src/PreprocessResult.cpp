#include "updraft/uds/PreprocessResult.h"

namespace updraft::uds
{

Diagnostic PreprocessResult::make(int file, int line, int col, Diagnostic::Severity sev, const std::string& msg) const
{
    Diagnostic diagnostic;
    diagnostic.severity = sev;
    const bool known = file >= 0 && std::size_t(file) < files.size();
    diagnostic.file = known ? files[std::size_t(file)].name : std::string();
    diagnostic.line = line;
    diagnostic.col = col;
    diagnostic.message = msg;

    if (known)
    {
        for (int f = file; files[std::size_t(f)].parent >= 0; f = files[std::size_t(f)].parent)
        {
            diagnostic.includedFrom.push_back(files[std::size_t(files[std::size_t(f)].parent)].name + ":" +
                                              std::to_string(files[std::size_t(f)].parentLine));
        }
    }

    return diagnostic;
}

} // namespace updraft::uds
