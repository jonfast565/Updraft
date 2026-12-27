// +--------------------------------------------------------------------------------------------------+
// | File:        StatePrep.h                                                                         |
// | Description: Run by the installer (`updraftd prepare-state`, as root/Administrators) before the  |
// |              agent's first start, so that a state directory or config another user created first |
// |              (on Windows anyone may create folders in ProgramData) is never trusted: - a state   |
// |              directory that is a link, or owned by anyone but this user/root                     |
// |              (SYSTEM/Administrators), is moved aside whole and created anew; - one we own is     |
// |              restricted (POSIX 0700; Windows: protected DACL for SYSTEM, Administrators, this    |
// |              user), then every entry in it that fails TrustedPath::isTrusted (someone else's, a  |
// |              link, writable by others) is moved to a quarantine directory beside it; - an        |
// |              untrusted config is moved aside; a missing config is created from `sample`          |
// |              (owner-only).                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// Run by the installer (`updraftd prepare-state`, as root/Administrators) before the agent's first start, so that a
// state directory or config another user created first (on Windows anyone may create folders in ProgramData) is never
// trusted:
//  - a state directory that is a link, or owned by anyone but this user/root (SYSTEM/Administrators), is moved aside
//    whole and created anew;
//  - one we own is restricted (POSIX 0700; Windows: protected DACL for SYSTEM, Administrators, this user), then every
//    entry in it that fails TrustedPath::isTrusted (someone else's, a link, writable by others) is moved to a
//    quarantine directory beside it;
//  - an untrusted config is moved aside; a missing config is created from `sample` (owner-only).
// Nothing is deleted: what was moved aside is listed in *done for the operator. Separators may be '/' or '\\'.
// The Windows branch of the checks is untested.
class UPDRAFT_AGENT_EXPORT StatePrep
{
public:
    static bool prepare(const std::string& stateDir, const std::string& config, const std::string& sample,
                        std::vector<std::string>* done, std::string* err);

private:
    static std::string normalize(const std::string& p);
    static std::string stamp();
    static bool moveAside(const std::string& path, const std::string& destDir, std::vector<std::string>* done,
                          std::string* err);
    static bool quarantineContents(const std::string& dir, std::vector<std::string>* done, std::string* err);
    static bool prepareConfig(const std::string& config, const std::string& sample, std::vector<std::string>* done,
                              std::string* err);
};

} // namespace updraft::agent
