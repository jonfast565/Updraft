// +--------------------------------------------------------------------------------------------------+
// | File:        FilesGrant.h                                                                        |
// | Description: The files of one machine: to look around and get them, or also to send, move and    |
// |              delete them.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/SessionGrant.h"

#include <string>

namespace updraft::fleet
{

// The files of one machine: to look around and get them, or also to send, move and delete them. Its own grant: it
// reaches everything the agent may read.
struct UPDRAFT_FLEET_EXPORT FilesGrant : SessionGrant
{
    bool change = false;

    static bool read(const base::Json& o, FilesGrant* out, std::string* why);

    static base::Json toJson(const FilesGrant& g) { return commonJson(g).set("scope", scopeName(g.change)); }

    static std::string scopeName(bool change) { return change ? "control" : "view"; }
};

} // namespace updraft::fleet
