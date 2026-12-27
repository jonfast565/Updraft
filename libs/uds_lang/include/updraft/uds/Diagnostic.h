// +--------------------------------------------------------------------------------------------------+
// | File:        Diagnostic.h                                                                        |
// | Description: An error or warning of a script, with file, line, column and the chain of includes  |
// |              that led there.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_lang/Export.h"

#include <string>
#include <vector>

namespace updraft::uds
{

struct UPDRAFT_UDS_LANG_EXPORT Diagnostic
{
    enum class Severity
    {
        Error,
        Warning
    };
    Severity severity = Severity::Error;
    std::string file;
    int line = 0;
    int col = 0; // 1-based, UTF-16 units; approximate when defines/continuations changed the line
    std::string message;
    std::vector<std::string> includedFrom; // "file:line" chain, innermost first

    // "file:line:col: error: message" (+ "  included from ..." lines)
    std::string toString() const;
};

// Any list of diagnostics holds an error.
template <class List>
bool hasErrors(const List& d)
{
    for (const auto& x : d)
    {
        if (x.severity == Diagnostic::Severity::Error)
        {
            return true;
        }
    }

    return false;
}

} // namespace updraft::uds
