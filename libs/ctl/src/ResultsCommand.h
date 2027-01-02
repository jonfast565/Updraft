// +--------------------------------------------------------------------------------------------------+
// | File:        ResultsCommand.h                                                                    |
// | Description: updraftctl fleet results COMMAND...                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/results/Collector.h"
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
    // The same where --out is for the files that come: how it went is said beside (stderr).
    static int beside(const updraft::base::CommandLine& p, const std::string& command,
                      std::shared_ptr<updraft::sealed_script::PageReader> reader);
    static void addOptions(updraft::base::CommandLine* p,
                           const std::string& prefix); // --wait, --timeout, --format ... (push: a prefix for the help)
    static std::string badOptions(const updraft::base::CommandLine& p); // "" when they make sense
    static std::optional<int> seconds(const std::string& text);         // "90s", "20m", "2h"; a bare number is minutes

private:
    static int usage(const std::string& why);
    static updraft::base::CommandLine options();
    // The exit code when there is nothing more to do: a usage mistake, or --help.
    static std::optional<int> readArguments(const std::vector<std::string>& args, updraft::base::CommandLine* line);
    // The plan of --rollout and the ring of --ring. An exit code when that was all.
    static std::optional<int> readRollout(const std::vector<std::string>& args, const updraft::base::CommandLine& line,
                                          updraft::results::Collector::Request* request, int* ring);
};
