#include "updraft/fleet_setup/NewFleet.h"

#include "updraft/accounts/AccountRules.h"
#include "updraft/base/AppPaths.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/base/Url.h"
#include "updraft/certs/Renewal.h"
#include "updraft/fleet/Approvers.h"
#include "updraft/keys/ApprovalKey.h"

namespace updraft::fleet_setup
{

using accounts::AccountRules;
using base::Crypto;
using base::Fs;
using base::Json;
using base::Process;
using base::Text;
using certs::Issuer;
using certs::Renewal;
using certs::TrustEditor;

namespace
{

constexpr std::chrono::hours kRootLasts{ 24 * 3650 };
const char* const kProgram =
#ifdef _WIN32
    "updraftfleetd.exe";
#else
    "updraftfleetd";
#endif

Issuer::Validity from(std::chrono::seconds lasts)
{
    const auto start = std::chrono::floor<std::chrono::seconds>(base::Time::now()) -
                       std::chrono::minutes(5); // a machine's clock may be a little behind
    return { start, start + lasts };
}

}

// Beside this program, in a build folder beside its own, or where the system looks for programs.
NewFleet::Place NewFleet::Place::usual()
{
    Place p;

    const std::string here = Process::executableDir();
    for (const char* way : { "/", "/../updraft-fleet-server/", "/../../../../updraft-fleet-server/" })
    {
        if (const std::string f = Fs::cleanPath(here + way + kProgram);
            p.program.empty() && !here.empty() && Fs::existsAny(f))
        {
            p.program = f;
        }
    }

    if (p.program.empty())
    {
        p.program = Process::findExecutable(kProgram);
    }

    if (p.carried = OwnServer::Carried::usual(); p.carried)
    {
        p.program = p.carried->dir + "/bin/" + kProgram;
    }

    p.folder = base::AppPaths::stateDir(base::AppPaths::Scope::User) + "/fleet-server";
    p.service = ServerService::system();
    return p;
}

NewFleet::NewFleet(Place place, keys::KeyRing& ring, keys::KnownFleet& known)
    : m_place(std::move(place)),
      m_ring(ring),
      m_known(known)
{}

NewFleet::~NewFleet()
{
    if (!m_adopted)
    {
        undo();
    }

    base::Secret::wipe(m_root.secretKey);
    base::Secret::wipe(m_person.secretKey);
}

// ---- what can be known before ------------------------------------------------------------------------------------------

std::string NewFleet::whyNot() const
{
    if (const std::string why = m_place.service->problem(); !why.empty())
    {
        return why;
    }

    if (m_place.program.empty())
    {
        return "The fleet server's program is not on this computer.";
    }

    if (Fs::existsAny(m_place.folder))
    {
        return "There is a fleet server's data on this computer already, in " + m_place.folder + ".";
    }

    if (!m_ring.lasting())
    {
        return "This computer has no store for keys that lasts.";
    }

    const auto root = m_known.root();
    if (root && m_ring.hasRootKey(root->key()))
    {
        return "This computer keeps the root key of " + root->name() + ". It would be lost.";
    }

    if (const auto saved = m_ring.savedRoot(); saved && !saved->copied)
    {
        return "This computer has the only copy of another fleet's root key. It would be lost.";
    }

    return {};
}

std::string NewFleet::replaces() const
{
    const auto root = m_known.root();
    return root ? root->name() : std::string();
}

std::string NewFleet::fleetProblem(const std::string& name)
{
    if (name.empty())
    {
        return {};
    }

    std::string why;
    return Issuer::makeRoot(name, Crypto::generateKeyPair().secretKey, from(kRootLasts), &why) ? std::string() : why;
}

// One name for the sign-in and for the signing account, so it has to suit both.
std::string NewFleet::userProblem(const std::string& typed)
{
    if (typed.empty())
    {
        return {};
    }

    const std::string name = AccountRules::userName(typed);

    if (name == kServer)
    {
        return "The server has that name.";
    }

    return name.empty() || !Account::validId(name)
               ? "Up to 64 letters a-z, digits, '-', '_' and '.', starting with a letter or digit."
               : std::string();
}

std::string NewFleet::personProblem(const std::string& name)
{
    if (name.empty())
    {
        return {};
    }

    if (const std::string why = AccountRules::checkDisplayName(name); !why.empty())
    {
        return why;
    }

    return ApproverLabel::valid(name) ? std::string() : "One line of characters that all show.";
}

std::string NewFleet::passwordProblem(const std::string& password, const std::string& user)
{
    return password.empty()
               ? std::string()
               : AccountRules::checkPassword(AccountRules::normalPassword(password), AccountRules::userName(user));
}

std::string NewFleet::hostProblem(const std::string& host)
{
    if (host.empty())
    {
        return {};
    }

    const auto u = base::Url::parse("https://" + host + "/");
    return u && u->host() == host && host.find_first_of(":/@?# ") == std::string::npos
               ? std::string()
               : "Only the name or address, as in fleet.example.com.";
}

std::string NewFleet::pemProblem(const std::string& file, bool key)
{
    if (file.empty())
    {
        return {};
    }

    if (!Fs::isAbsolute(file))
    {
        return "Choose the file.";
    }

    std::string why;
    const auto text = Fs::readFile(file, 1024 * 1024, &why);

    if (!text)
    {
        return why;
    }

    const bool fits = text->find(key ? "PRIVATE KEY-----" : "-----BEGIN CERTIFICATE-----") != std::string::npos;
    return fits ? std::string() : key ? "There is no private key in it (PEM)." : "There is no certificate in it (PEM).";
}

// ---- making it ---------------------------------------------------------------------------------------------------------

std::string NewFleet::serve(const Wanted& w)
{
    if (const std::string why = whyNot(); !why.empty())
    {
        return why;
    }

    const bool named = !w.fleet.empty() && !w.user.empty() && !w.password.empty() &&
                       (!w.open() || (!w.host.empty() && !w.tlsCert.empty() && !w.tlsKey.empty()));
    if (!named)
    {
        return "Something is not filled in.";
    }

    for (const std::string& why :
         {
             fleetProblem(w.fleet), userProblem(w.user), personProblem(w.person), passwordProblem(w.password, w.user),
             hostProblem(w.host), pemProblem(w.tlsCert, false), pemProblem(w.tlsKey, true)
         })
    {
        if (!why.empty())
        {
            return why;
        }
    }

    const std::string why = make(w);

    if (!why.empty())
    {
        undo();
    }

    return why;
}

std::string NewFleet::make(const Wanted& w)
{
    std::string why, request;
    m_user = AccountRules::userName(w.user);
    m_root = Crypto::generateKeyPair();
    m_person = Crypto::generateKeyPair();
    m_certificate = Issuer::makeRoot(w.fleet, m_root.secretKey, from(kRootLasts), &why);

    if (!m_certificate)
    {
        return why;
    }

    if (!Fs::makeDirs(Fs::utf8(Fs::path(m_place.folder).parent_path()), &why) ||
        !base::TrustedPath::makePrivateDir(m_place.folder, 0700, &why))
    {
        return why;
    }

    if (m_place.carried)
    {
        const OwnServer own(m_place.folder, m_place.service);
        if (why = own.bring(*m_place.carried, &m_place.program); why.empty())
        {
            why = own.note(m_place.carried->version);
        }

        if (!why.empty())
        {
            return why;
        }
    }

    if (why = writeConfig(w); !why.empty())
    {
        return why;
    }

    if (why = askServer(w, &request); !why.empty())
    {
        return why;
    }

    if (why = trustThem(w, request); !why.empty())
    {
        return why;
    }

    m_url = (w.open() ? "https://" + w.host : std::string("http://127.0.0.1")) + ":" + std::to_string(w.port);
    m_started = true;
    return m_place.service->start({ m_place.program, at("server.json"), at("server.log") });
}

std::string NewFleet::writeConfig(const Wanted& w) const
{
    Json c;
    c.set("bind", w.open() ? "0.0.0.0" : "127.0.0.1")
        .set("port", w.port)
        .set("data", "fleet.sqlite")
        .set("desk", true)
        .set("updates", "updates")
        .set("updates_upload", true)
        .set("root", "root.pem")
        .set("ready", OwnServer::kReady);
    c.set("approver", Json().set("account", kServer).set("keys", "keys"));

    if (w.open())
    {
        c.set("tls", w.tlsCert).set("tls_key", w.tlsKey);
    }

    std::string why;
    const bool written = Fs::makeDirs(at("updates"), &why) &&
                         Fs::writeFileAtomic(at("root.pem"), m_certificate->pem(), Fs::Access::KeepOrShared, &why) &&
                         Fs::writeFileAtomic(at("server.json"), c.dump(2) + "\n", Fs::Access::Private, &why);
    return written ? std::string() : why;
}

// The server program checks its settings, makes the account and its own key, and answers with the request for that key's certificate.
std::string NewFleet::askServer(const Wanted& w, std::string* request) const
{
    const std::string hash = base::PasswordHash::make(AccountRules::normalPassword(w.password), m_place.cost);

    if (hash.empty())
    {
        return "There is not enough memory to protect the password.";
    }

    std::string why;

    if (!Fs::writeFileAtomic(at("first.json"),
                             Json().set("user", m_user).set("name", w.person).set("password_hash", hash).dump(),
                             Fs::Access::Private, &why))
    {
        return why;
    }

    Process::Options o;
    o.timeoutMs = 60000;
    o.mergeStderr = false;
    o.captureStderr = true;
    const auto r =
        Process::run(m_place.program, { "setup", "--config", at("server.json"), "--first", at("first.json") }, o);

    if (!r.ok())
    {
        const auto lines = Text::split(Text::trimmed(r.errorOutput), '\n');
        std::string said = lines.empty() ? std::string() : lines.back();

        if (said.starts_with("error: "))
        {
            said.erase(0, 7);
        }

        return "The fleet server could not start: " +
               (said.empty() ? (r.error.empty() ? "it gave no reason" : r.error) : said);
    }

    const auto answer = Json::parse(Text::trimmed(r.output), &why);
    if (answer)
    {
        *request = (*answer)["request"].asString();
    }

    return request->empty() ? "The fleet server gave no answer." : std::string();
}

std::string NewFleet::trustThem(const Wanted& w, const std::string& request)
{
    std::string why;
    const auto server = Renewal::parse(request, &why),
               person = Renewal::parse(Renewal::make(m_user, m_person.secretKey, {}), &why);
    auto root = Issuer::with(*m_certificate, m_root.secretKey, &why);
    auto editor = root ? TrustEditor::open(std::move(*root), {}, {}, &why) : std::nullopt;

    if (!server || !person || !editor)
    {
        return why;
    }

    if (server->account() != kServer)
    {
        return "The fleet server asked for another account than its own.";
    }

    const auto lasts = from(AccountCertificate::kLasts);
    why = editor->add(person->request(),
                      { Account::Kind::Person, w.person, fleet::Rights::possible(Account::Kind::Person), {} }, lasts);

    if (why.empty())
    {
        why = editor->add(
            server->request(),
            { Account::Kind::Service, "Fleet server", { Right::kPolicy, Right::kSoftware, Right::kSettings }, {} },
            lasts);
    }

    if (!why.empty())
    {
        return why;
    }

    const auto done = editor->finish(base::Time::now(), &why);

    if (!done)
    {
        return why;
    }

    m_trust = *done;
    const std::string file = at("updates") + "/" + TrustFile::kName;
    const bool written = Fs::writeFileAtomic(file + ".sig", m_trust.signature, Fs::Access::KeepOrShared, &why) &&
                         Fs::writeFileAtomic(file, m_trust.json, Fs::Access::KeepOrShared, &why);
    return written ? std::string() : why;
}

// ---- and keeping it ----------------------------------------------------------------------------------------------------

std::string NewFleet::adopt()
{
    std::string why;

    if (!m_started)
    {
        return "There is no server yet.";
    }

    if (!m_ring.saveRootKey(m_root.secretKey, false, &why))
    {
        return why;
    }

    if (!m_ring.add(m_person.secretKey, &why))
    {
        std::string ignored;
        m_ring.removeRootKey(&ignored, true);
        return why;
    }

    m_adopted = true; // the keys are safe: from here on nothing is taken away any more

    if (!m_known.setRoot(*m_certificate, &why))
    {
        return why;
    }

    return m_known.take(m_trust.json, m_trust.signature, &why) == Trust::Taken::Refused ? why : std::string();
}

void NewFleet::undo()
{
    if (m_adopted || !m_certificate)
    {
        return; // whatever is there is not ours
    }

    if (m_started)
    {
        m_place.service->stop();
    }

    m_started = false;
    Fs::removeTree(m_place.folder);
    m_certificate.reset();
}

} // namespace updraft::fleet_setup
