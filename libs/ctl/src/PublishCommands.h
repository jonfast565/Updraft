// +--------------------------------------------------------------------------------------------------+
// | File:        PublishCommands.h                                                                   |
// | Description: Publisher commands.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "SignedFile.h"
#include "updraft/base/CommandLine.h"
#include "updraft/publish/ManifestInput.h"

#include <optional>
#include <string>
#include <vector>

// Publisher commands. Each takes the arguments after its command name and returns the process exit code.
class PublishCommands
{
public:
    static int delta(const std::vector<std::string>& args);
    static int approvePackage(const std::vector<std::string>& args); // approve-package FILE.upkg --key K
    static int release(const std::vector<std::string>& args);        // release create ...
    static int policy(const std::vector<std::string>& args);         // policy show|promote|rollout|recall|...
    static int verify(const std::vector<std::string>& args);

private:
    static updraft::base::CommandLine releaseOptions();
    static int readInput(const updraft::base::CommandLine& line, const std::vector<std::string>& packages,
                         updraft::publish::ManifestInput* in);
    static std::vector<std::string>
    filesOf(const updraft::publish::ManifestInput& in); // what travels with the release besides the manifest
    static int failed(const std::string& why);          // a check that found something wrong
    static int verifyTrust(const updraft::base::CommandLine& line, const std::string& doc,
                           const std::string& signature);
    static int buildDeltas(const updraft::base::CommandLine& p, const std::string& dir,
                           updraft::publish::ManifestInput* in);
    static updraft::base::CommandLine policyOptions();
    static int releaseSigner(const updraft::base::CommandLine& p, const std::string& key);
    static std::string readManifest(const std::string& text, std::string* said);
    static std::string readPolicy(const std::string& text, std::string* said);
    static std::string readCatalog(const std::string& text, std::string* said);
    static std::optional<SignedFile> kindOf(const std::string& text);
};
