// +--------------------------------------------------------------------------------------------------+
// | File:        MimeApps.h                                                                          |
// | Description: [Default Applications] in a mimeapps.list: sets `mime` to `value` ("" removes the   |
// |              line).                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"
#include "updraft/uds/OpEnv.h"

#include <cstring>

namespace updraft::uds
{

// [Default Applications] in a mimeapps.list: sets `mime` to `value` ("" removes the line). With `onlyIfCurrent`, does
// nothing unless the current value is that (uninstall: the user may have picked another app since).
// *previous gets the value it replaced. Journaled (the file is backed up), not logged as an installed file.
class MimeApps
{
public:
    static bool setDefault(OpEnv& env, const std::string& op, const std::string& file, const std::string& mime,
                           const std::string& value, const std::string& onlyIfCurrent, std::string* previous,
                           OpOutcome* out);

private:
    static std::vector<std::string> read(const std::string& file);

    static std::string keyOf(const std::string& line)
    {
        return base::Text::trimmedUnicode(line.substr(0, line.find('=')));
    }

    static std::string valueOf(const std::string& line)
    {
        const std::size_t eq = line.find('=');

        return eq == std::string::npos ? std::string() : base::Text::trimmedUnicode(line.substr(eq + 1));
    }

    static void find(const std::vector<std::string>& lines, const std::string& mime, int* group, int* at, int* end);

    static bool same(std::string x, std::string y)
    {
        std::erase(x, ';');
        std::erase(y, ';');
        return base::Text::trimmedUnicode(x) == base::Text::trimmedUnicode(y);
    }

    static void edit(std::vector<std::string>& lines, const std::string& mime, const std::string& value, int group,
                     int at, int end);
};

} // namespace updraft::uds
