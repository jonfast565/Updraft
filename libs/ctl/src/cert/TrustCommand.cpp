#include "TrustCommand.h"

#include "cert/TrustText.h"
#include "TrustOption.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/model/KeyFingerprint.h"

#include <optional>
#include <string>
#include <vector>

using namespace updraft;
using base::CommandLine;
using base::Fs;
using certs::Certificate;
using keys::KeyRing;
using keys::KnownFleet;

int TrustCommand::run(const std::vector<std::string>& args, const CertVerb::World& w)
{
    CommandLine line("updraftctl fleet trust", "The fleet this computer works for");

    TrustOption::add(&line);
    line.add({ "server", "url", "Take the newest trust file from this fleet server", "" })
        .positionals(0, 1, "[ROOT.pem]");

    std::string why;

    const auto fail = [&](const std::string& text)
    {
        w.err << "error: " << text << "\n";
        return CertVerb::kFail;
    };

    if (!line.parse(args, &why))
    {
        w.err << "error: " << why << "\n" << line.helpText();
        return CertVerb::kUsage;
    }

    if (line.helpRequested())
    {
        w.out << line.helpText();
        return CertVerb::kOk;
    }

    if (!line.positional().empty())
    {
        const auto pem = Fs::readFile(line.positional()[0], Certificate::kMaxPem, &why);
        const auto root = pem ? Certificate::parseRoot(*pem, &why) : std::nullopt;

        if (!root || !KnownFleet::shared().setRoot(*root, &why))
        {
            return fail(why);
        }

        w.out << "this computer trusts the root of " << root->name() << ": " << KeyFingerprint::of(root->key()) << "\n";
    }

    const bool look = line.isSet("server") || line.isSet("trust") || line.positional().empty();
    if (!look)
    {
        return CertVerb::kOk;
    }

    const auto found = TrustOption::find(
        line, line.isSet("server") ? TrustOption::fromServer(line.value("server")) : TrustOption::Fetch(), &why);

    if (!found)
    {
        return fail(why);
    }

    w.out << "root " << KeyFingerprint::of(found->root()) << "\n";
    TrustText::print(*found->file(), w.out);

    const auto mine = KeyRing::shared().approver();
    const auto me = mine ? KnownFleet::shared().holder(mine->publicKey) : std::nullopt;
    if (mine)
    {
        w.out << (me ? "you are " + me->name()
                     : "the key saved here belongs to no account (updraftctl cert request ID)")
              << "\n";
    }

    return CertVerb::kOk;
}
