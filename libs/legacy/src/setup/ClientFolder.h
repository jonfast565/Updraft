// +--------------------------------------------------------------------------------------------------+
// | File:        ClientFolder.h                                                                      |
// | Description: What a client wrote into its own folder while it ran, which no package knows of.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Ground.h"

#include <string>

namespace updraft::legacy
{

// What a client wrote into its own folder while it ran, which no package knows of.
class ClientFolder
{
public:
    ClientFolder(Host& host, Computer& computer, const std::string& folder)
        : m_ground(host, computer),
          m_folder(m_ground.script(folder))
    {}

    // Takes away what is only its work, with `own` also the settings, the history and the computer's key. The folder
    // goes when nothing else is in it.
    void clear(bool own);

private:
    void removeTree(const std::string& folder, int depth);

    Ground m_ground;
    std::string m_folder;
};

} // namespace updraft::legacy
