// +--------------------------------------------------------------------------------------------------+
// | File:        ActivationServerMain.h                                                              |
// | Description: Reads the license activation server's command line and runs it.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ActivationServer.h"
#include "updraft/base/CommandLine.h"

#include <cstdlib>

class ActivationServerMain
{
public:
    static updraft::base::CommandLine commandLine();

    static bool options(const updraft::base::CommandLine& c, ActivationServer::Options* o, std::string* err);
};
