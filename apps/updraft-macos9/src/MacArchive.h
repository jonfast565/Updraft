// +--------------------------------------------------------------------------------------------------+
// | File:        MacArchive.h                                                                        |
// | Description: Installs what is in a StuffIt archive: the application, or the folder with one,     |
// |              goes into the Applications folder of the same disk.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MacFolder.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/Payload.h"
#include "updraft/legacy/RunRequest.h"
#include "updraft/legacy/RunResult.h"
#include "updraft/stuffit/StuffIt.h"

#include <Files.h>
#include <functional>
#include <string>
#include <vector>

namespace updraft::macos9
{

// Installs what is in a StuffIt archive: the application, or the folder with one, goes into the Applications folder of
// the same disk. What was there before goes into the Trash, where anybody can get it back.
class MacArchive
{
public:
    static legacy::RunResult install(legacy::Host& host, const legacy::RunRequest& request,
                                     const std::function<void()>& tick);

private:
    static constexpr OSType kApplication = 'APPL';
    static std::string unpack(legacy::Host& host, const legacy::RunRequest& request, const MacFolder& to,
                              const std::function<void()>& tick);
    static std::string applications(const std::string& wanted, const MacFolder& area, MacFolder* out);
    static std::vector<legacy::Payload::Item> list(const MacFolder& folder);
    static std::string place(const std::string& name, const MacFolder& from, const MacFolder& to);
    static bool toTrash(const FSSpec& item, FSSpec* there);
    static bool move(const FSSpec& item, const MacFolder& to);
    static bool sameApplication(const MacFolder& a, const MacFolder& b, const std::string& name);
    static OSType creatorOf(const MacFolder& folder, const std::string& name); // 0: not an application
    static bool holdsApplication(const MacFolder& folder);
};

} // namespace updraft::macos9
