// +--------------------------------------------------------------------------------------------------+
// | File:        CertCommand.h                                                                       |
// | Description: updraftctl cert: certificates, accounts and the trust file.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/CertVerb.h"
#include "updraft/base/CommandLine.h"

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>

// updraftctl cert: certificates, accounts and the trust file.
class CertCommand
{
public:
    static int run(const std::vector<std::string>& args);
    static int run(const std::vector<std::string>& args, const CertVerb::World& world);

private:
    using MakeVerb = std::unique_ptr<CertVerb> (*)(const updraft::base::CommandLine&, const CertVerb::World&);

    static updraft::base::CommandLine options();
    static const std::map<std::string, MakeVerb>& verbs();

    template <class Verb>
    static std::unique_ptr<CertVerb> make(const updraft::base::CommandLine& line, const CertVerb::World& world)
    {
        return std::make_unique<Verb>(line, world);
    }
};
