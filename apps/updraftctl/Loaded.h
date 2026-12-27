// +--------------------------------------------------------------------------------------------------+
// | File:        Loaded.h                                                                            |
// | Description: "SCRIPT or .upkg" resolved into a program, with the payload directory kept alive by |
// |              `tmp`.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Cli.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/uds/Program.h"

#include <cstdio>
#include <cstdlib>
#include <memory>

using namespace updraft;

// "SCRIPT or .upkg" resolved into a program, with the payload directory kept alive by `tmp`.
struct Loaded
{
    std::optional<uds::Program> program;
    std::string payloadDir;
    std::unique_ptr<base::ScratchDir> tmp;

    bool load(const Cli& c, const std::string& input, bool forUninstall);

private:
    bool unpack(const std::string& input, bool forUninstall);
};
