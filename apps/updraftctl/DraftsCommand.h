// +--------------------------------------------------------------------------------------------------+
// | File:        DraftsCommand.h                                                                     |
// | Description: updraftctl fleet drafts [list | show ID | sign ID | decline ID]: commands that an   |
// |              AI client proposed.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/Command.h"
#include "updraft/model/Trust.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// updraftctl fleet drafts [list | show ID | sign ID | decline ID]: commands that an AI client proposed. Signing one
// makes a command of one's own that does the same.
class DraftsCommand
{
public:
    static int run(const std::vector<std::string>& args); // after "drafts"

private:
    struct Draft
    {
        // fit to be printed
        std::string id;
        std::string by;
        std::string reason;
        std::string until;
        std::optional<updraft::fleet::Command> command; // read from the draft's own text; none: `problem`
        std::string problem;
    };

    static updraft::base::CommandLine options();
    static int bad(const std::string& why);
    static int fail(const std::string& why);

    explicit DraftsCommand(const updraft::base::CommandLine& p);
    std::optional<updraft::base::Json> call(const std::string& method, const std::string& path, const std::string& body,
                                            std::string* why) const;
    std::optional<std::vector<Draft>> waiting(std::string* why) const;
    std::optional<Draft> find(const std::string& id, std::string* why) const;
    static void print(const Draft& d);
    bool confirmed(const std::string& question) const;
    int list() const;
    int show(const std::string& id) const;
    int approve(const std::string& id) const;
    std::optional<std::int64_t> lastSerial(const std::string& account, std::string* why) const;
    // A command of one's own that does what the draft does.
    updraft::fleet::BuiltCommand again(const updraft::fleet::Command& draft, const std::string& account,
                                       std::int64_t lastSerial) const;
    // A script is sealed to the machines it is for. The exit code when it was not.
    std::optional<int> seal(const updraft::fleet::Command& draft, const std::string& secretKey,
                            const updraft::Trust& trust, updraft::fleet::BuiltCommand* built) const;
    int send(const updraft::fleet::Command& command, const std::string& secretKey) const;
    int settle(const std::string& id, const std::string& command) const;
    int deny(const std::string& id) const;

    const updraft::base::CommandLine& m_p;
    std::string m_server;
    std::string m_token;
};
