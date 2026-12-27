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
#include <optional>

class ActivationServerMain
{
public:
    static int main(int argc, char** argv);

    static updraft::base::CommandLine commandLine();

    static bool options(const updraft::base::CommandLine& c, ActivationServer::Options* o, std::string* err);

private:
    static std::optional<int> read(int argc, char** argv, ActivationServer::Options* options);
    static int serve(const ActivationServer::Options& options);
};
