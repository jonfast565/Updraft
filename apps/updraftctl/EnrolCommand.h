#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <string>
#include <vector>

// updraftctl fleet init: writes an agent.json an agent accepts, with everything a machine's owner decides switched off.
class EnrolCommand {
public:
    static int run(const std::vector<std::string> &args);   // the arguments after "init"

private:
    explicit EnrolCommand(updraft::base::CommandLine p) : m_p(std::move(p)) {}
    int write() const;
    bool where(updraft::base::Json *o, std::string *why) const;
    bool rootCertificate(updraft::base::Json *o, std::string *why) const;
    bool products(updraft::base::Json *o, std::string *why) const;
    bool report(updraft::base::Json *o, std::string *why) const;
    static void switchedOff(updraft::base::Json *o);
    static int bad(const std::string &why);

    updraft::base::CommandLine m_p;
};
