// +--------------------------------------------------------------------------------------------------+
// | File:        Programs.h                                                                          |
// | Description: What a window needs from its system to show programs and end them, with the rights  |
// |              of whoever sits there: never through the client, which may have more.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Program.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy
{

// What a window needs from its system to show programs and end them, with the rights of whoever sits there: never
// through the client, which may have more.
class UPDRAFT_LEGACY_EXPORT Programs
{
public:
    virtual ~Programs() = default;
    // One's own, without the system's and Updraft's; of the services only those named. nullopt: it can't be read now.
    virtual std::optional<std::vector<Program>> list(const std::vector<std::string>& services) = 0;
    // "" = it was asked to close, or is ended or restarted; else why not.
    virtual std::string end(const Program& program, bool force) = 0;

    static bool
    ofWindows(std::string_view
                  file); // by its file's name: Windows' own, without which it stops or loses its desktop, or Updraft's
};

} // namespace updraft::legacy
