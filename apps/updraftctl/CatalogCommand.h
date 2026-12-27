// +--------------------------------------------------------------------------------------------------+
// | File:        CatalogCommand.h                                                                    |
// | Description: updraftctl catalog: the software a fleet offers (catalog.json beside                |
// |              channels.json).                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"

#include <string>
#include <vector>

// updraftctl catalog: the software a fleet offers (catalog.json beside channels.json). `grant` lets a package in and is
// signed with a person's key on this computer; everything else is signed by the fleet server (--server), or by a person
// with the right `software`.
class CatalogCommand
{
public:
    static int run(const std::vector<std::string>& args);

private:
    static updraft::base::CommandLine options();
};
