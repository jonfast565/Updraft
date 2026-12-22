#pragma once
#include "updraft/base/CommandLine.h"

#include <optional>
#include <string>
#include <vector>

// updraftctl fleet results COMMAND... | --rollout ID: what a push came to on every machine it was for, together.
class ResultsCommand {
public:
    static int run(const std::vector<std::string> &args);   // the arguments after "fleet results"
    // `fleet push --wait`: the same, for the command just sent.
    static int afterPush(const updraft::base::CommandLine &p, const std::string &command);
    static void addOptions(updraft::base::CommandLine *p, const std::string &prefix);   // --wait, --timeout, --format ... (push: a prefix for the help)
    static std::string badOptions(const updraft::base::CommandLine &p);                  // "" when they make sense
    static std::optional<int> seconds(const std::string &text);                          // "90s", "20m", "2h"; a bare number is minutes
};
