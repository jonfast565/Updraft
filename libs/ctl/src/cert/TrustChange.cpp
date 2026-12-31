#include "TrustChange.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/certs/ReadOut.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/Rights.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/model/Right.h"
#include "updraft/model/Trust.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace updraft;
using base::Fs;
using base::Text;
using base::Time;
using certs::Certificate;
using certs::Issuer;
using certs::ReadOut;
using certs::Renewal;
using certs::TrustEditor;
using keys::KeyRing;
using keys::KnownFleet;
using keys::ApprovalKey;

std::vector<std::string> TrustChange::commandRights() const
{
    std::vector<std::string> out;

    for (const auto& entry : fleet::Rights::table())
    {
        if (m_p.isSet("automation") ? entry.automation : entry.person)
        {
            out.push_back(fleet::Rights::of(entry.action));
        }
    }

    return out;
}

std::vector<std::string> TrustChange::rights(std::string* why) const
{
    std::vector<std::string> out;

    for (const std::string& part : Text::split(m_p.value("may"), ','))
    {
        const std::string trimmed = Text::trimmed(part);

        if (trimmed == "commands")
        {
            const std::vector<std::string> all = commandRights();

            out.insert(out.end(), all.begin(), all.end());
            continue;
        }

        const bool command = trimmed.starts_with("command:");
        const bool known =
            command ? fleet::CommandCodec::actionFromName(trimmed.substr(8)).has_value() : Right::known(trimmed);
        if (!known)
        {
            *why = "\"" + trimmed + "\" is not a right";

            return {};
        }

        out.push_back(trimmed);
    }

    std::ranges::sort(out);
    out.erase(std::unique(out.begin(), out.end()), out.end());

    if (out.empty())
    {
        *why = "say what the account may do: --may release,policy,command:install";
    }

    return out;
}

// A file, or the account of one that waits at the place this works with.
std::optional<Renewal> TrustChange::readRequest(const std::string& what, std::string* why) const
{
    if (what.empty())
    {
        *why = "name the request: its file, or its account";

        return std::nullopt;
    }

    if (Fs::existsAny(what))
    {
        const auto text = Fs::readFile(what, Renewal::kMaxBytes, why);

        return text ? Renewal::parse(*text, why) : std::nullopt;
    }

    const auto content = !m_p.isSet("trust") ? m_place.read(why) : std::nullopt;

    if (!content)
    {
        if (why->empty())
        {
            *why = "there is no request " + what;
        }

        return std::nullopt;
    }

    std::vector<Renewal> those;

    for (const Renewal& one : content->requests)
    {
        if (one.account() == what)
        {
            those.push_back(one);
        }
    }

    if (those.size() > 1)
    {
        const auto matches = [&](const Renewal& one)
        {
            return ReadOut::compare(m_p.value("fingerprint"), one.fingerprint()) != ReadOut::Says::Same;
        };

        std::erase_if(those, matches);
    }

    if (those.size() == 1)
    {
        return those.front();
    }

    const auto hasAccount = [&](const Renewal& one)
    {
        return one.account() == what;
    };

    *why = std::ranges::none_of(content->requests, hasAccount)
               ? "no request of " + what + " waits"
               : "more than one key waits as " + what +
                     ", and one may be a thief's: say which with --fingerprint, as its owner reads it out";

    return std::nullopt;
}

// The server could have put a key of its own there, and a file is only as good as the way it came.
std::string TrustChange::unproven(const Renewal& request) const
{
    if (KeyRing::shared().holds(request.fingerprint()))
    {
        return {}; // made on this computer
    }

    const auto says = ReadOut::compare(m_p.value("fingerprint"), request.fingerprint());

    if (says == ReadOut::Says::Nothing)
    {
        return "nothing proves that this key is of " + request.account() +
               ": have whoever made it read out its fingerprint, and add --fingerprint with at least the first " +
               std::to_string(ReadOut::kLeast) + " characters";
    }

    if (says != ReadOut::Says::Same)
    {
        return ReadOut::problem(says);
    }

    m_w.out << "the fingerprint fits as far as it was given. All of it: " << request.fingerprint() << "\n";
    return {};
}

std::optional<Issuer> TrustChange::issuer(const std::string& certificate, const std::string& keyFile, std::string* why)
{
    const auto pem = Fs::readFile(certificate, Certificate::kMaxPem, why);
    auto root = pem ? Certificate::parseRoot(*pem, why) : std::nullopt;

    if (!root)
    {
        return std::nullopt;
    }

    auto key = ApprovalKey::load(keys::KeyRef::file(keyFile));

    if (!key.ok())
    {
        *why = key.error;

        return std::nullopt;
    }

    return Issuer::with(std::move(*root), std::move(key.key), why);
}

std::optional<TrustEditor> TrustChange::editor(std::string* why) const
{
    for (const char* need : { "root", "root-key" })
    {
        if (!m_p.isSet(need))
        {
            *why = std::string("this needs --") + need + " FILE";

            return std::nullopt;
        }
    }

    auto root = issuer(m_p.value("root"), m_p.value("root-key"), why);
    auto from = root ? m_place.read(why) : std::nullopt;

    if (!from)
    {
        return std::nullopt;
    }

    m_from = std::move(*from);

    // What this computer has seen is the measure, if it is this fleet it knows: an older file may leave out that
    // somebody was revoked.
    const Trust given = Certificate::trustIn(root->certificate());
    const std::string& key = given.root();
    Trust seen = KnownFleet::shared().trust();
    Trust after = seen;

    if (!m_from.json.empty())
    {
        after.take(m_from.json, m_from.signature, why, m_from.roots);
    }

    why->clear();

    const bool ours = !seen.root().empty() && (seen.root() == key || seen.home() == key || after.root() == key);
    auto edited = m_from.edit(std::move(*root), ours ? seen : given, why);

    if (!edited && m_p.isSet("trust") && !m_place.onServer() && !m_p.isSet("round"))
    {
        *why = m_p.value("trust") + ": " + *why;
    }

    return edited;
}

int TrustChange::save(TrustEditor& e, const std::string& said, const std::string& roots) const
{
    std::string why;
    std::string next;
    const auto result = e.finish(Time::now(), &why);

    if (!result)
    {
        return fail(why);
    }

    const std::string& chain = roots.empty() ? m_from.roots : roots;

    if (why = m_place.write(m_from, *result, chain, &next); !why.empty())
    {
        return fail(why);
    }

    KnownFleet::shared().take(result->json, result->signature, &why,
                              chain); // the newest this computer knows of from now on

    for (const std::string& w : e.file().warnings(Time::now()))
    {
        m_w.err << "warning: " << w << "\n";
    }

    m_w.out << said << "\ntrust file " << e.file().serial << ": " << next << "\n";
    return kOk;
}
