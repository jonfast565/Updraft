// +--------------------------------------------------------------------------------------------------+
// | File:        ScratchDir.h                                                                        |
// | Description: A new, empty, owner-only folder under the system temp folder, removed with          |
// |              everything in it when this goes away.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <string>

namespace updraft::base
{

// A new, empty, owner-only folder under the system temp folder, removed with everything in it when this goes away.
class UPDRAFT_BASE_EXPORT ScratchDir
{
public:
    ScratchDir();
    ~ScratchDir();
    ScratchDir(const ScratchDir&) = delete;
    ScratchDir& operator=(const ScratchDir&) = delete;

    bool isValid() const { return !m_path.empty(); }

    const std::string& path() const { return m_path; } // empty when it could not be made

private:
    std::string m_path;
};

} // namespace updraft::base
