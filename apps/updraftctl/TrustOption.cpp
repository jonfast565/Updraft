#include "TrustOption.h"

#include "HttpSync.h"

#include "updraft/base/Fs.h"
#include "updraft/fleet/Signers.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/keys/SigningKey.h"

#include <cstdlib>
#include <iostream>

using namespace updraft;
using base::CommandLine;
using base::Fs;
using keys::KnownFleet;

namespace {

std::string env(const char *name)
{
    const char *v = std::getenv(name);
    return v ? v : "";
}

// A new key signs from the moment the trust file lists its certificate.
void switchToNewKey(const Trust &trust)
{
    keys::KeyRing &ring = keys::KeyRing::shared();
    const auto next = ring.next();
    std::string why;
    if (!next || !trust.file()->holder(KeyFingerprint::of(next->publicKey))) return;
    if (ring.activateNext(&why)) std::cerr << "note: your new key has its certificate and signs from now on\n";
    else std::cerr << "warning: " << why << "\n";
}

} // namespace

void TrustOption::add(CommandLine *p)
{
    p->add({"root", "file", "The fleet's root certificate (or UPDRAFT_ROOT; default: the one of `updraftctl fleet trust`)", ""})
        .add({"trust", "file", "The trust file, with its signature in FILE.sig (or UPDRAFT_TRUST; default: the published one)", ""});
}

std::string TrustOption::rootFile(const CommandLine &p) { return p.isSet("root") ? p.value("root") : env("UPDRAFT_ROOT"); }
bool TrustOption::given(const CommandLine &p) { return !rootFile(p).empty() || KnownFleet::shared().root(); }

std::optional<TrustOption::Files> TrustOption::read(const std::string &file, std::string *why)
{
    const auto json = Fs::readFile(file, TrustFile::kMaxBytes, why), sig = json ? Fs::readFile(file + ".sig", Signatures::kMaxBytes, why) : std::nullopt;
    if (!sig) return std::nullopt;
    return Files{*json, *sig};
}

TrustOption::Fetch TrustOption::beside(const std::string &policyFile)
{
    return [file = TrustFile::beside(policyFile)](std::string *why) { return read(file, why); };
}

TrustOption::Fetch TrustOption::fromServer(const std::string &server)
{
    return [server](std::string *why) -> std::optional<Files> {
        std::string base = server;
        while (base.ends_with('/')) base.pop_back();
        Files out;
        for (const auto &[suffix, into] : {std::pair{"", &out.json}, std::pair{".sig", &out.signature}}) {
            io::HttpRequest req;
            req.method = "GET";
            req.url = base + "/updates/" + TrustFile::kName + suffix;   // no token: it is there for every machine
            req.timeoutMs = 30000;
            const HttpSync::Reply r = HttpSync::run(std::move(req));
            if (r.status != 200 || !r.error.empty()) { *why = "the fleet server hands out no trust file"; return std::nullopt; }
            *into = r.body;
        }
        return out;
    };
}

std::optional<Trust> TrustOption::find(const CommandLine &p, const Fetch &fetch, std::string *why)
{
    const std::string rootAt = rootFile(p), trustAt = p.isSet("trust") ? p.value("trust") : env("UPDRAFT_TRUST");
    KnownFleet once{std::string()};
    if (!rootAt.empty()) {
        const auto pem = Fs::readFile(rootAt, certs::Certificate::kMaxPem, why);
        const auto root = pem ? certs::Certificate::parseRoot(*pem, why) : std::nullopt;
        if (!root) { *why = "the root certificate " + rootAt + ": " + *why; return std::nullopt; }
        once.setRoot(*root, why);
    }
    KnownFleet &fleet = rootAt.empty() ? KnownFleet::shared() : once;
    if (const std::string bad = fleet.problem(); !bad.empty()) { *why = bad; return std::nullopt; }
    if (!fleet.root()) { *why = "this computer does not know your fleet's root certificate. Say which once: updraftctl fleet trust ROOT.pem, or give --root FILE"; return std::nullopt; }

    std::string missing, refused;
    const auto found = !trustAt.empty() ? read(trustAt, &missing) : fetch ? fetch(&missing) : std::nullopt;
    if (!trustAt.empty() && !found) { *why = "the trust file " + trustAt + ": " + missing; return std::nullopt; }
    const bool bad = found && fleet.take(found->json, found->signature, &refused) == Trust::Taken::Refused;
    if (bad && (!trustAt.empty() || !fleet.trust().file())) { *why = "the trust file is refused: " + refused; return std::nullopt; }
    if (bad) std::cerr << "warning: the published trust file is refused, the one known here is used: " << refused << "\n";
    Trust trust = fleet.trust();
    if (!trust.file()) { *why = "there is no trust file (" + (missing.empty() ? std::string("give --trust FILE") : missing) + ")"; return std::nullopt; }
    if (rootAt.empty()) switchToNewKey(trust);
    return trust;
}

std::string TrustOption::accountOf(const Trust &trust, const std::string &secretKey)
{
    return fleet::Signer::of(trust, KeyFingerprint::of(keys::SigningKey::publicKeyOf(secretKey))).account;
}
