#include "TrustOption.h"

#include "HttpSync.h"

#include "updraft/base/Fs.h"
#include "updraft/fleet/Approver.h"
#include "updraft/fleet/Fetch.h"
#include "updraft/fleet/Rights.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/RootChain.h"
#include "updraft/model/Signatures.h"

#include <cstdlib>
#include <iostream>

using namespace updraft;
using base::CommandLine;
using base::Fs;
using keys::KnownFleet;

std::string TrustOption::env(const char* name)
{
    const char* v = std::getenv(name);

    return v ? v : "";
}

void TrustOption::add(CommandLine* p)
{
    p->add(
    {
        "root", "file", "The fleet's root certificate (or UPDRAFT_ROOT; default: the one of `updraftctl fleet trust`)",
        ""
    })
        .add(
        {
            "trust", "file",
            "The trust file, with its signature in FILE.sig (or UPDRAFT_TRUST; default: the published one)", ""
        });
}

std::string TrustOption::rootFile(const CommandLine& p)
{
    return p.isSet("root") ? p.value("root") : env("UPDRAFT_ROOT");
}

bool TrustOption::given(const CommandLine& p)
{
    return !rootFile(p).empty() || KnownFleet::shared().root();
}

std::optional<TrustOption::Files> TrustOption::read(const std::string& file, std::string* why)
{
    const auto json = Fs::readFile(file, TrustFile::kMaxBytes, why);
    const auto sig = json ? Fs::readFile(file + ".sig", Signatures::kMaxBytes, why) : std::nullopt;

    if (!sig)
    {
        return std::nullopt;
    }

    return Files
    {
        *json,
        *sig,
        Fs::readFile(RootChain::beside(file), RootChain::kMaxBytes).value_or(std::string())
    };
}

TrustOption::Fetch TrustOption::beside(const std::string& policyFile)
{
    return [file = TrustFile::beside(policyFile)](std::string* why)
    {
        return read(file, why);
    };
}

TrustOption::Fetch TrustOption::fromServer(const std::string& server)
{
    return [server](std::string* why) -> std::optional<Files>
    {
        std::string base = server;

        while (base.ends_with('/'))
        {
            base.pop_back();
        }

        Files out;

        const std::string name = TrustFile::kName;
        for (const auto& [file, into] :
        {
            std::pair{ name, &out.json },
            std::pair{ name + ".sig", &out.signature },
            std::pair{ RootChain::beside(name), &out.roots }
        })
        {
            io::HttpRequest req;
            req.method = "GET";
            req.url = base + "/updates/" + file; // no token: it is there for every machine
            req.timeoutMs = 30000;
            const HttpSync::Reply reply = HttpSync::run(std::move(req));

            if (reply.status == 404 && into == &out.roots)
            {
                continue; // it never had another root
            }

            if (reply.status != 200 || !reply.error.empty())
            {
                *why = "the fleet server hands out no trust file";

                return std::nullopt;
            }

            *into = reply.body;
        }

        return out;
    };
}

std::shared_ptr<KnownFleet> TrustOption::fleetOf(const std::string& rootAt, std::string* why)
{
    if (rootAt.empty())
    {
        return std::shared_ptr<KnownFleet>(std::shared_ptr<void>(), &KnownFleet::shared());
    }

    const auto pem = Fs::readFile(rootAt, certs::Certificate::kMaxPem, why);
    const auto root = pem ? certs::Certificate::parseRoot(*pem, why) : std::nullopt;

    if (!root)
    {
        *why = "the root certificate " + rootAt + ": " + *why;

        return nullptr;
    }

    const auto once = std::make_shared<KnownFleet>(std::string());

    once->setRoot(*root, why);
    return once;
}

bool TrustOption::take(KnownFleet* fleet, const std::optional<Files>& found, bool chosen, std::string* why)
{
    std::string refused;
    const bool bad =
        found && fleet->take(found->json, found->signature, &refused, found->roots) == Trust::Taken::Refused;

    if (bad && (chosen || !fleet->trust().file()))
    {
        *why = "the trust file is refused: " + refused;

        return false;
    }

    if (bad)
    {
        std::cerr << "warning: the published trust file is refused, the one known here is used: " << refused << "\n";
    }

    return true;
}

void TrustOption::switchToNewKey(KnownFleet* fleet)
{
    std::string trouble;
    if (fleet->switchToNewKey(keys::KeyRing::shared(), &trouble))
    {
        std::cerr << "note: your new key has its certificate and approves from now on\n";
    }
    else if (!trouble.empty())
    {
        std::cerr << "warning: " << trouble << "\n";
    }
}

std::shared_ptr<KnownFleet> TrustOption::fleet(const CommandLine& line, const Fetch& fetch, std::string* why,
                                               Files* files)
{
    const std::string rootAt = rootFile(line);
    const std::string trustAt = line.isSet("trust") ? line.value("trust") : env("UPDRAFT_TRUST");
    const std::shared_ptr<KnownFleet> known = fleetOf(rootAt, why);

    if (!known)
    {
        return nullptr;
    }

    KnownFleet& fleet = *known;

    if (const std::string bad = fleet.problem(); !bad.empty())
    {
        *why = bad;

        return nullptr;
    }

    if (!fleet.root())
    {
        *why =
            "this computer does not know your fleet's root certificate. Say which once: updraftctl fleet trust ROOT.pem, or give --root FILE";

        return nullptr;
    }

    std::string missing;
    const auto found = !trustAt.empty() ? read(trustAt, &missing) : fetch ? fetch(&missing) : std::nullopt;

    if (!trustAt.empty() && !found)
    {
        *why = "the trust file " + trustAt + ": " + missing;

        return nullptr;
    }

    if (!take(&fleet, found, !trustAt.empty(), why))
    {
        return nullptr;
    }

    if (!fleet.trust().file())
    {
        *why = "there is no trust file (" + (missing.empty() ? std::string("give --trust FILE") : missing) + ")";

        return nullptr;
    }

    if (files)
    {
        *files = { fleet.trust().json(), fleet.trust().signature(), found ? found->roots : std::string() };
    }

    if (!rootAt.empty())
    {
        return known;
    }

    switchToNewKey(&fleet);
    return known;
}

std::optional<Trust> TrustOption::find(const CommandLine& p, const Fetch& fetch, std::string* why)
{
    const auto known = TrustOption::fleet(p, fetch, why);

    return known ? std::optional(known->trust()) : std::nullopt;
}

std::string TrustOption::accountOf(const Trust& trust, const std::string& secretKey)
{
    return fleet::Approver::of(trust, KeyFingerprint::of(keys::ApprovalKey::publicKeyOf(secretKey))).account;
}
