// +--------------------------------------------------------------------------------------------------+
// | File:        OutputFollower.h                                                                    |
// | Description: Shows what a command or an install writes on a machine, as it comes, and then its   |
// |              result.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Admin.h"
#include "updraft/base/Json.h"
#include "updraft/sealed_script/PageReader.h"

#include <optional>
#include <string>

// Shows what a command or an install writes on a machine, as it comes, and then its result.
class OutputFollower
{
public:
    static constexpr int kGuardedMinutes =
        60; // how long a snapshot, and a push after one, is waited for and valid; also a revert
    static constexpr int kForever = 10 * 365 * 24 * 60;
    static constexpr int kPending = -1; // no result that says how it went: never taken for a failure

    explicit OutputFollower(const Admin& admin)
        : m_admin(admin)
    {}

    // The output as it comes and then the result; kPending when it has not ended after `minutes` (0: no waiting).
    int follow(const std::string& id, const std::string& log, const std::string& machine, int minutes,
               updraft::sealed_script::PageReader* reader = nullptr, bool automatic = false) const;
    // Automation signed it, so no key here opens what it wrote; the server does. That the server says so is only the
    // reason to look.
    bool automatic(const std::string& id, updraft::sealed_script::PageReader& reader) const;

private:
    bool approvedByAutomation(const std::string& id, updraft::sealed_script::PageReader& reader) const;
    // One page of what follow() shows.
    std::optional<updraft::base::Json> outputPage(const std::string& path, const std::string& log,
                                                  const std::string& machine, std::int64_t after,
                                                  std::string* why) const;
    static void printChunks(const updraft::base::Json& page);
    // The exit code after the last page: of `log`, or without one of the command `id`.
    int finish(const updraft::base::Json& page, const std::string& id, const std::string& log,
               const std::string& machine, bool gone) const;
    int installResult(const std::string& machine, const std::string& log, bool gone = false) const;
    int result(const std::string& id, const std::string& machine, bool truncated) const;
    static int notKnown(const std::string& why);

    const Admin& m_admin;
};
