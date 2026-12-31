// +--------------------------------------------------------------------------------------------------+
// | File:        EnrollCommand.h                                                                     |
// | Description: updraftctl fleet init: writes an agent.json an agent accepts (--old: a config.jsn   |
// |              for the clients of old systems), with everything a machine's owner decides switched |
// |              off.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <string>
#include <vector>

// updraftctl fleet init: writes an agent.json an agent accepts (--old: a config.jsn for the clients of old systems),
// with everything a machine's owner decides switched off.
class EnrollCommand
{
public:
    static int run(const std::vector<std::string>& args); // the arguments after "init"

private:
    static updraft::base::CommandLine options();

    explicit EnrollCommand(updraft::base::CommandLine p)
        : m_p(std::move(p))
    {}

    int write() const;
    bool forOld(updraft::base::Json* o,
                std::string* why) const; // a config.jsn for Windows 3.1 to 8.1, System 6 to Mac OS 9 or old Mac OS X
    bool forAgent(updraft::base::Json* o, std::string* why) const;
    int save(const std::string& text, const std::string& file) const;
    bool where(updraft::base::Json* o, std::string* why) const;
    bool rootCertificate(updraft::base::Json* o, std::string* why) const;
    void products(updraft::base::Json* o) const;
    updraft::base::Json groups() const;
    std::string serverUrl() const; // without /v1/report
    void report(updraft::base::Json* o) const;
    static void switchedOff(updraft::base::Json* o);
    static int bad(const std::string& why);

    updraft::base::CommandLine m_p;
};
