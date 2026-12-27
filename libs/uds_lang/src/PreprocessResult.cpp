#include "updraft/uds/PreprocessResult.h"

namespace updraft::uds
{

Diagnostic PreprocessResult::make(int file, int line, int col, Diagnostic::Severity sev, const std::string& msg) const
{
    Diagnostic d;
    d.severity = sev;
    const bool known = file >= 0 && std::size_t(file) < files.size();
    d.file = known ? files[std::size_t(file)].name : std::string();
    d.line = line;
    d.col = col;
    d.message = msg;

    if (known)
    {
        for (int f = file; files[std::size_t(f)].parent >= 0; f = files[std::size_t(f)].parent)
        {
            d.includedFrom.push_back(files[std::size_t(files[std::size_t(f)].parent)].name + ":" +
                                     std::to_string(files[std::size_t(f)].parentLine));
        }
    }

    return d;
}

} // namespace updraft::uds
