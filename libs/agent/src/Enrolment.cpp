#include "updraft/agent/Enrolment.h"

#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/Joining.h"
#include "updraft/agent/MachineIdentity.h"
#include "updraft/base/Arch.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Os.h"
#include "updraft/base/Platform.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/certs/Certificate.h"
#include "updraft/model/Account.h"
#include "updraft/model/AccountCertificate.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/MachineKey.h"
#include "updraft/model/Right.h"
#include "updraft/model/TrustFile.h"

#include <utility>

namespace updraft::agent
{

using base::Fs;
using base::Json;
using certs::Certificate;

std::string Enrolment::machineOf(const AgentConfig& c)
{
    return MachineKey::idFor(Certificate::trustIn(*Certificate::parse(c.rootCertificate, nullptr)).home(), c.machineId);
}

std::string Enrolment::reportUrl(std::string server)
{
    while (server.ends_with('/'))
    {
        server.pop_back();
    }

    return server.ends_with("/v1/report") ? server : server + "/v1/report";
}

bool Enrolment::read(const std::string& file, const std::string& sha256, Request* r, std::string* why)
{
    const auto fail = [why](const std::string& reason)
    {
        *why = reason;
        return false;
    };

    const auto text = Fs::readFile(file, 2 * Certificate::kMaxPem, why);

    if (!text)
    {
        return false;
    }

    if (base::Crypto::sha256Hex(*text) != sha256)
    {
        return fail("the request is not the one that was made in the window");
    }

    const auto parsed = Json::parse(*text, why);

    if (!parsed)
    {
        return false;
    }

    for (const auto& [key, to] :
         { std::pair<const char*, std::string*>{ "server", &r->server }, { "root", &r->root }, { "code", &r->code } })
    {
        if (!(*parsed)[key].isString() || (*parsed)[key].asString().empty())
        {
            return fail(std::string("the request has no ") + key);
        }

        *to = (*parsed)[key].asString();
    }

    return true;
}

std::optional<Json> Enrolment::ownFile(const Request& request, std::string* why)
{
    if (Fs::existsAny(request.config))
    {
        const auto text = Fs::readFile(request.config, CentralSettings::kMaxOwn, why);
        const auto parsed = text ? Json::parse(*text, why) : std::nullopt;

        if (!parsed || !parsed->isObject())
        {
            *why = request.config + ": " + (why->empty() ? "it is not an object" : *why);
            return std::nullopt;
        }

        return parsed;
    }

    if (request.server.empty() || (request.rootFile.empty() && request.root.empty()))
    {
        *why = "there is no " + request.config + " yet: give --server and --root";
        return std::nullopt;
    }

    Json object = Json::Object{};
    object.set("scope", request.scope == Scope::User ? "user" : "system").set("products", Json::Array{});
    return object;
}

bool Enrolment::setRoot(const Request& request, Json* object, std::string* why)
{
    if (request.rootFile.empty() && request.root.empty())
    {
        return true;
    }

    const auto pem =
        request.root.empty() ? Fs::readFile(request.rootFile, Certificate::kMaxPem, why) : std::optional(request.root);
    const auto root = pem ? Certificate::parseRoot(*pem, why) : std::nullopt;

    if (!root)
    {
        *why = (request.root.empty() ? request.rootFile : "the root certificate") + ": " + *why;
        return false;
    }

    const std::string& has = (*object)["root_certificate"].asString();
    if (!has.empty() && has != root->text())
    {
        *why = "this machine belongs to a fleet with another root certificate: remove " + request.config +
               " and its state first";
        return false;
    }

    object->set("root_certificate", root->text());
    return true;
}

void Enrolment::setServer(const std::string& server, Json* object)
{
    if (server.empty())
    {
        return;
    }

    const std::string url = reportUrl(server);
    Json report = (*object)["report"].isObject() ? (*object)["report"]
                                                 : Json().set("commands", true).set("live", true).set("identify", true);
    object->set("report", report.set("url", url));

    if (!object->contains("source") && !object->contains("policy_repo"))
    {
        object->set("source",
                    Json()
                        .set("kind", "https")
                        .set("url", url.substr(0, url.size() - std::string("v1/report").size()) + "updates/"));
    }
}

std::optional<AgentConfig> Enrolment::prepare(const Request& request, std::string* why)
{
    const auto fail = [why](const std::string& reason)
    {
        *why = reason;
        return std::nullopt;
    };

    auto object = ownFile(request, why);

    if (!object)
    {
        return std::nullopt;
    }

    const std::string before = object->dump();

    if (!setRoot(request, &*object, why))
    {
        return std::nullopt;
    }

    setServer(request.server, &*object);
    const std::string text = object->dump(2) + "\n";
    auto config = AgentConfig::fromJson(text, why);

    if (!config)
    {
        return fail(request.config + ": " + *why);
    }

    if (config->report.url.empty())
    {
        return fail("this agent has no fleet server: give --server");
    }

    config->file = request.config;

    if (object->dump() != before && !Fs::writeFileAtomic(request.config, text, Fs::Access::Private, why))
    {
        return fail(*why);
    }

    if (!base::TrustedPath::makePrivateDir(config->stateDir, 0700, why))
    {
        return fail("unsafe state directory: " + *why);
    }

    const auto body = [](const std::string&, const std::string&) {};
    MachineCopy::settle(&*config, true, body, MachineCopy::hardware());
    return config;
}

void Enrolment::join(const AgentConfig& config, const std::string& code, std::unique_ptr<io::HttpClient> http,
                     std::function<void(const std::string&)> done)
{
    // Held by the callback, which outlives this call.
    struct Run
    {
        MachineIdentity identity;
        std::unique_ptr<Joining> joining;
    };

    auto run = std::make_shared<Run>(Run
    {
        MachineIdentity(config.stateDir),
        nullptr
    });
    std::string why;
    run->identity.load(&why); // a damaged one is replaced: the machine is joining anyway
    run->joining =
        std::make_unique<Joining>(run->identity, std::move(http), config.report.url, config.github.userAgent);
    run->joining->join(code, machineOf(config),
                       [run, dir = config.stateDir, file = config.enrolCode.empty() ? std::string() : config.file,
                        done = std::move(done)](const Joining::Result& r)
                       {
                           if (r.ok)
                           {
                               Fs::remove(dir + MachineIdentity::kCodeFile);
                           }

                           if (r.ok && !file.empty())
                           {
                               dropCode(file);
                           }

                           done(r.ok ? std::string() : r.message);
                       });
}

std::string Enrolment::dropCode(const std::string& file)
{
    std::string why;
    const auto text = Fs::readFile(file, CentralSettings::kMaxOwn, &why);
    const auto parsed = text ? Json::parse(*text, &why) : std::nullopt;

    if (!parsed || !parsed->contains("enrol_code"))
    {
        return why;
    }

    Json::Object rest = parsed->object();
    rest.erase("enrol_code");
    return Fs::writeFileAtomic(file, Json(std::move(rest)).dump(2) + "\n", Fs::Access::Private, &why) ? std::string()
                                                                                                      : why;
}

std::string Enrolment::fingerprint(const AgentConfig& config, std::string* why)
{
    MachineIdentity identity(config.stateDir);

    if (!identity.load(why))
    {
        return {};
    }

    if (!identity.joined())
    {
        *why = "this machine has not joined a fleet server yet";
    }

    return identity.joined() ? KeyFingerprint::of(identity.key()) : std::string();
}

} // namespace updraft::agent
