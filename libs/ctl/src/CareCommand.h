// +--------------------------------------------------------------------------------------------------+
// | File:        CareCommand.h                                                                       |
// | Description: updraftctl fleet tag|note|except|forget: looking after machines on the fleet        |
// |              server.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <optional>
#include <string>
#include <vector>

// updraftctl fleet tag|note|except|forget: looking after machines on the fleet server. Nothing here is signed or
// reaches a machine.
class CareCommand
{
public:
    static bool owns(const std::string& verb);
    static int run(const std::vector<std::string>& args); // the verb and its arguments

private:
    static updraft::base::CommandLine options();
    static updraft::base::Json listOf(const std::vector<std::string>& v);
    static std::optional<std::string> firstInvalid(const std::vector<std::string>& tags);

    explicit CareCommand(const updraft::base::CommandLine& p)
        : m_p(p)
    {}

    int tag() const;
    int note() const;
    int except() const;
    int listExceptions() const;
    int forget() const;

    std::optional<updraft::base::Json> call(const std::string& method, const std::string& path,
                                            const updraft::base::Json& body, std::string* why) const;
    // The machines named with --machine, --where or --tag; empty after saying what is wrong.
    std::vector<std::string> chosen() const;
    static int bad(const std::string& why); // a usage mistake
    static int fail(const std::string& why);

    const updraft::base::CommandLine& m_p;
};
