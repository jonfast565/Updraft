// +--------------------------------------------------------------------------------------------------+
// | File:        ResultsCommand.h                                                                    |
// | Description: updraftctl fleet results COMMAND...                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/sealed_script/PageReader.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

// updraftctl fleet results COMMAND... | --rollout ID: what a push came to on every machine it was for, together.
class ResultsCommand
{
public:
    static int run(const std::vector<std::string>& args); // the arguments after "fleet results"
    // `fleet push --wait`: the same, for the command just sent.
    static int afterPush(const updraft::base::CommandLine& p, const std::string& command,
                         std::shared_ptr<updraft::sealed_script::PageReader> reader);
    static void addOptions(updraft::base::CommandLine* p,
                           const std::string& prefix); // --wait, --timeout, --format ... (push: a prefix for the help)
    static std::string badOptions(const updraft::base::CommandLine& p); // "" when they make sense
    static std::optional<int> seconds(const std::string& text);         // "90s", "20m", "2h"; a bare number is minutes
};
