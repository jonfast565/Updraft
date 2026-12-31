#include "CertCommand.h"

#include "cert/CertAllow.h"
#include "cert/CertChangeRoot.h"
#include "cert/CertDrop.h"
#include "cert/CertIssue.h"
#include "cert/CertMode.h"
#include "cert/CertPublish.h"
#include "cert/CertRenew.h"
#include "cert/CertReplace.h"
#include "cert/CertRequest.h"
#include "cert/CertRevoke.h"
#include "cert/CertRoot.h"
#include "cert/CertShow.h"
#include "cert/CertStatus.h"
#include "cert/CertTwoPeople.h"
#include "TrustOption.h"
#include "updraft/base/CommandLine.h"

#include <iostream>
#include <map>
#include <string>
#include <vector>

using namespace updraft;
using base::CommandLine;

CommandLine CertCommand::options()
{
    CommandLine line("updraftctl cert", "Certificates, accounts and the trust file");

    TrustOption::add(&line);
    TrustPlace::add(&line);
    line.add({ "root-key", "file", "The root's private key", "" })
        .add(
            { "new-root", "file", "change-root: the certificate that takes over (updraftctl cert root makes one)", "" })
        .add({ "new-root-key", "file", "change-root: its private key", "" })
        .add({ "out", "file", "root, request, status, --round: where to write it", "", { "o" } })
        .add(
        {
            "key-out", "file",
            "root, request: where to write the private key (request: default is this computer's key store)", ""
        })
        .add({ "may", "rights", "issue, allow: what the account may do, with commas between", "" })
        .add({ "label", "text", "issue: what to call it, for people", "" })
        .add({ "service", "", "issue: a service, such as a build system, not a person", "" })
        .add(
        {
            "automation", "",
            "issue: a key that approves commands without a person, for the machines given and at most 30 days", ""
        })
        .add(
        {
            "machine",
            "id",
            "issue, allow: only this machine (repeatable; issue without it: every machine)",
            "",
            {},
            true
        })
        .add({ "fingerprint", "text", "issue, replace, renew: of the key, as whoever made it reads it out", "" })
        .add(
        {
            "days", "n",
            "root, issue, renew: how long it lasts (default: 3650 for the root, 30 for automation, else 90)", ""
        })
        .positionals(
            1, 3,
            "root|request|status|issue|renew|replace|drop|revoke|allow|mode|two-people|change-root|publish|show [...]");
    return line;
}

int CertCommand::run(const std::vector<std::string>& args)
{
    return run(args, { std::cout, std::cerr });
}

int CertCommand::run(const std::vector<std::string>& args, const CertVerb::World& world)
{
    CommandLine line = options();

    std::string why;
    if (!line.parse(args, &why))
    {
        world.err << "error: " << why << "\n" << CertVerb::usage();
        return CertVerb::kUsage;
    }

    if (line.helpRequested())
    {
        world.out << CertVerb::usage() << "\n" << line.helpText();
        return CertVerb::kOk;
    }

    const auto verb = verbs().find(line.positional()[0]);

    if (verb == verbs().end())
    {
        world.err << CertVerb::usage();
        return CertVerb::kUsage;
    }

    return verb->second(line, world)->run();
}

const std::map<std::string, CertCommand::MakeVerb>& CertCommand::verbs()
{
    static const std::map<std::string, MakeVerb> kVerbs
    {
        {
            "root",
            &CertCommand::make<CertRoot>
        },
        {
            "request",
            &CertCommand::make<CertRequest>
        },
        {
            "issue",
            &CertCommand::make<CertIssue>
        },
        {
            "renew",
            &CertCommand::make<CertRenew>
        },
        {
            "replace",
            &CertCommand::make<CertReplace>
        },
        {
            "drop",
            &CertCommand::make<CertDrop>
        },
        {
            "revoke",
            &CertCommand::make<CertRevoke>
        },
        {
            "allow",
            &CertCommand::make<CertAllow>
        },
        {
            "mode",
            &CertCommand::make<CertMode>
        },
        {
            "two-people",
            &CertCommand::make<CertTwoPeople>
        },
        {
            "change-root",
            &CertCommand::make<CertChangeRoot>
        },
        {
            "publish",
            &CertCommand::make<CertPublish>
        },
        {
            "status",
            &CertCommand::make<CertStatus>
        },
        {
            "show",
            &CertCommand::make<CertShow>
        },
    };

    return kVerbs;
}
