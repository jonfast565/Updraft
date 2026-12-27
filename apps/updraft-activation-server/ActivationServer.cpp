#include "ActivationServer.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/model/CarriedProof.h"
#include "updraft/model/RootChain.h"
#include "updraft/model/TrustFile.h"

#include <algorithm>
#include <map>

using updraft::CarriedProof;
using updraft::DocumentKind;
using updraft::Right;
using updraft::base::Crypto;
using updraft::base::Json;
using updraft::base::Text;
using updraft::base::Time;
using updraft::http::HttpServer;

ActivationServer::ActivationServer(Options o)
    : m_opt(std::move(o))
{}

ActivationServer::~ActivationServer()
{
    m_server.reset(); // no more requests: then the delayed answers' thread

    if (!m_timerThread.joinable())
    {
        return;
    }

    m_timers.stop();
    m_timerThread.join();
}

bool ActivationServer::start(std::string* err)
{
    if (!m_book.load(m_opt.dataFile, err))
    {
        return false;
    }

    if (!m_opt.approvalKey.empty() && !CarriedProof::check(DocumentKind::Activation, Right::kActivation,
                                                           proven("{}", m_opt.approvalKey), m_opt.rootKey, err))
    {
        *err = "installers would refuse what this key signs: " + *err;
        return false;
    }

    HttpServer::Options ho;
    ho.bindAddress = m_opt.bindAddress;
    ho.port = m_opt.port;
    ho.tlsCert = m_opt.tlsCert;
    ho.tlsKey = m_opt.tlsKey;
    m_server = std::make_unique<HttpServer>(ho,
                                            [this](const ResponderPtr& s, const Request& r)
                                            {
                                                handle(s, r);
                                            });

    if (!m_server->start(err))
    {
        m_server.reset();
        return false;
    }

    m_timerThread = std::thread(
        [this]
        {
            m_timers.run();
        });
    return true;
}

Json ActivationServer::message(bool ok, const std::string& text)
{
    return Json().set("ok", ok).set("message", text);
}

std::optional<Json> ActivationServer::object(const std::string& body)
{
    return HttpServer::parseObject(body);
}

void ActivationServer::save()
{
    m_book.save(m_opt.dataFile);
}

void ActivationServer::handle(const ResponderPtr& s, const Request& r)
{
    std::lock_guard lock(m_lock);
    const bool post = r.method == "POST";

    if (r.path == "/v1/activate")
    {
        return post ? activate(s, r) : reply(s, 405, message(false, "use POST"));
    }

    if (r.path == "/v1/deactivate")
    {
        return post ? deactivate(s, r) : reply(s, 405, message(false, "use POST"));
    }

    if (r.path == "/health")
    {
        return reply(s, 200, Json().set("ok", true));
    }

    if (r.path.rfind("/admin/", 0) == 0)
    {
        return admin(s, r);
    }

    reply(s, 404, message(false, "not found"));
}

// ---------- the installers' endpoints ----------

// True when the fault answered (or dropped) the request itself.
bool ActivationServer::applyFault(Fault f, const ResponderPtr& s, const Request& r)
{
    switch (f)
    {
    case Fault::Drop:
        s->abort();
        return true;
    case Fault::Http500:
        replyRaw(s, 500, "internal error");
        return true;
    case Fault::Garbage:
        replyRaw(s, 200, "{\"ok\": tru", { { "Content-Type", "application/json" } });
        return true;
    case Fault::Delay:
        // answer normally, but late (after the client's timeout, in the tests); the client may have gone by then
        m_timers.post(
            [this, s, r, ms = m_faultMs]
            {
                m_timers.after(std::chrono::milliseconds(ms),
                               [this, s, r]
                               {
                                   std::lock_guard lock(m_lock);

                                   if (s->connected())
                                   {
                                       activate(s, r, false);
                                   }
                               });
            });
        return true;
    default:
        return false;
    }
}

void ActivationServer::activate(const ResponderPtr& s, const Request& r, bool withFault)
{
    const Fault fault = withFault ? m_fault : Fault::None;

    if (withFault && m_faultCount > 0 && --m_faultCount == 0)
    {
        m_fault = Fault::None;
    }

    if (applyFault(fault, s, r))
    {
        return;
    }

    const auto req = object(r.body);

    if (!req || (*req)["key"].asString().empty() || (*req)["machine_id"].asString().empty() ||
        (*req)["nonce"].asString().empty())
    {
        return reply(s, 400, message(false, "bad request"));
    }

    grant(s, *req, fault);
}

void ActivationServer::grant(const ResponderPtr& s, const Json& req, Fault fault)
{
    const std::string nonce = req["nonce"].asString(), machine = req["machine_id"].asString(),
                      product = req["product"].asString();
    const auto answer = [&](bool approved, const std::string& text, const Json& values = {})
    {
        Json o = message(approved, text).set("nonce", nonce);

        if (approved)
        {
            o.set("values", values);
        }

        reply(s, 200, o, true);
    };

    const auto it = m_book.keys.find(Text::trimmedUnicode(req["key"].asString()));

    if (fault == Fault::Refuse || it == m_book.keys.end() ||
        (!it->second.product.empty() && it->second.product != product))
    {
        return answer(false, "This license key is not valid.");
    }

    LicenseKey& k = it->second;

    if (k.revoked)
    {
        return answer(false, "This license key has been revoked.");
    }

    if (!k.expires.empty() && k.expires < LicenseBook::today())
    {
        return answer(false, "This license key expired on " + k.expires + ".");
    }

    const bool known = std::any_of(k.activations.begin(), k.activations.end(),
                                   [&](const Activation& a)
                                   {
                                       return a.machine == machine;
                                   });

    if (!known && int(k.activations.size()) >= k.seats)
    {
        return answer(false, "All " + std::to_string(k.seats) +
                                 " activations of this license key are in use. Deactivate another computer first.");
    }

    if (!known)
    {
        k.activations.push_back(
            { machine, product, req["version"].asString(), req["platform"].asString(), Time::now() });
        save();
    }

    Json values = k.values;
    values.set("EDITION", k.edition).set("SEATS", std::to_string(k.seats));

    if (!k.expires.empty())
    {
        values.set("EXPIRES", k.expires);
    }

    if (fault == Fault::BadSignature)
    {
        const Json body = message(true, "Activated.").set("nonce", nonce).set("values", values);
        return replyRaw(s, 200, proven(body.dump(), Crypto::generateKeyPair().secretKey),
                        { { "Content-Type", "application/json" } });
    }

    answer(true, known ? "Already activated on this computer." : "Activated.", values);
}

// Frees the seat a computer holds. The key is identified by its SHA-256 (installers never keep the key itself).
// Idempotent: a computer that holds no seat gets "ok" too.
void ActivationServer::deactivate(const ResponderPtr& s, const Request& r)
{
    if (m_fault == Fault::Drop)
    {
        return s->abort();
    }

    if (m_fault == Fault::Http500)
    {
        return replyRaw(s, 500, "internal error");
    }

    const auto req = object(r.body);
    const std::string nonce = req ? (*req)["nonce"].asString() : "",
                      hash = req ? Text::lower((*req)["key_sha256"].asString()) : "";
    const std::string machine = req ? (*req)["machine_id"].asString() : "";

    if (!req || hash.empty() || machine.empty() || nonce.empty())
    {
        return reply(s, 400, message(false, "bad request"));
    }

    for (auto& [name, k] : m_book.keys)
    {
        if (Crypto::sha256Hex(k.key) != hash)
        {
            continue;
        }

        const auto removed = std::erase_if(k.activations,
                                           [&](const Activation& a)
                                           {
                                               return a.machine == machine;
                                           });

        if (removed)
        {
            save();
        }

        return reply(s, 200, message(true, removed ? "Seat freed." : "This computer held no seat.").set("nonce", nonce),
                     true);
    }

    reply(s, 200, message(false, "This license key is not valid.").set("nonce", nonce), true);
}

// ---------- admin / test API ----------

void ActivationServer::admin(const ResponderPtr& s, const Request& r)
{
    if (!HttpServer::bearerMatches(r, m_opt.adminToken))
    {
        return reply(s, 401, message(false, "admin token required"));
    }

    Parts parts; // admin, keys, KEY, revoke

    for (std::string& p : Text::split(r.path, '/'))
    {
        if (!p.empty())
        {
            parts.push_back(std::move(p));
        }
    }

    parts.resize(std::max<std::size_t>(parts.size(), 4));
    const std::string& what = parts[1];

    if (what == "reset" && r.method == "POST")
    {
        m_book.keys.clear();
        m_fault = Fault::None;
        m_faultCount = -1;
        save();
        return reply(s, 200, Json().set("ok", true));
    }

    if (what == "fault" && r.method == "POST")
    {
        return adminFault(s, r);
    }

    if (what == "keys")
    {
        return adminKeys(s, r, parts);
    }

    if (what == "activations")
    {
        return adminActivations(s, r, parts);
    }

    reply(s, 404, message(false, "unknown admin request"));
}

void ActivationServer::adminFault(const ResponderPtr& s, const Request& r)
{
    static const std::map<std::string, Fault> modes =
    {
        {
            "none",
            Fault::None
        },
        {
            "reject",
            Fault::Refuse
        },
        {
            "delay",
            Fault::Delay
        },
        {
            "drop",
            Fault::Drop
        },
        {
            "http500",
            Fault::Http500
        },
        {
            "garbage",
            Fault::Garbage
        },
        {
            "badsig",
            Fault::BadSignature
        }
    };

    const auto o = object(r.body);
    const std::string mode = o ? (*o)["mode"].asString() : "";

    if (!o || !modes.count(mode))
    {
        return reply(s, 400, message(false, "mode: none|reject|delay|drop|http500|garbage|badsig"));
    }

    m_fault = modes.at(mode);
    m_faultMs = LicenseBook::intOr((*o)["ms"], 5000);
    m_faultCount = LicenseBook::intOr((*o)["count"], -1);
    reply(s, 200, Json().set("ok", true).set("mode", mode));
}

void ActivationServer::adminKeys(const ResponderPtr& s, const Request& r, const Parts& parts)
{
    const std::string& key = parts[2];

    if (key.empty() && r.method == "GET")
    {
        Json all = Json::Array{};

        for (const auto& [name, k] : m_book.keys)
        {
            all.push(LicenseBook::keyJson(k));
        }

        return reply(s, 200, Json().set("ok", true).set("keys", all));
    }

    if (key.empty() && r.method == "POST")
    {
        return addKey(s, r);
    }

    const auto it = m_book.keys.find(key);

    if (it == m_book.keys.end())
    {
        return reply(s, 404, message(false, "no such key"));
    }

    const bool whole = parts[3].empty();

    if (r.method == "GET" && whole)
    {
        return reply(s, 200, Json().set("ok", true).set("key", LicenseBook::keyJson(it->second)));
    }

    if (r.method == "DELETE" && whole)
    {
        m_book.keys.erase(it);
    }
    else if (r.method == "POST" && parts[3] == "revoke")
    {
        it->second.revoked = true;
    }
    else
    {
        return reply(s, 404, message(false, "unknown admin request"));
    }

    save();
    reply(s, 200, Json().set("ok", true));
}

void ActivationServer::addKey(const ResponderPtr& s, const Request& r)
{
    const auto o = object(r.body);
    LicenseKey k;
    const std::string expires = o ? (*o)["expires"].asString() : "";

    if (o)
    {
        k.key = Text::trimmedUnicode((*o)["key"].asString());
        k.edition = (*o)["edition"].isString() ? (*o)["edition"].asString() : "standard";
        k.product = (*o)["product"].asString();
        k.seats = LicenseBook::intOr((*o)["seats"], 1);

        if ((*o)["values"].isObject())
        {
            k.values = (*o)["values"];
        }

        k.expires = expires;
    }

    if (!o || k.key.empty() || k.seats < 1 || (!expires.empty() && !LicenseBook::isDate(expires)))
    {
        return reply(s, 400, message(false, "need {key, edition?, seats>=1?, expires YYYY-MM-DD?, product?, values?}"));
    }

    if (const auto old = m_book.keys.find(k.key); old != m_book.keys.end())
    {
        k.activations = old->second.activations; // replacing keeps them
    }

    const Json saved = LicenseBook::keyJson(k);
    m_book.keys[k.key] = std::move(k);
    save();
    reply(s, 201, Json().set("ok", true).set("key", saved));
}

void ActivationServer::adminActivations(const ResponderPtr& s, const Request& r, const Parts& parts)
{
    const std::string &key = parts[2], &machine = parts[3];

    if (r.method == "GET")
    {
        Json all = Json::Array{};

        for (const auto& [name, k] : m_book.keys)
        {
            if (!key.empty() && k.key != key)
            {
                continue;
            }

            const Json json = LicenseBook::keyJson(k); // kept: the loop reads into it
            for (Json a : json["activations"].array())
            {
                all.push(a.set("key", k.key));
            }
        }

        return reply(s, 200, Json().set("ok", true).set("activations", all));
    }

    if (r.method != "DELETE" || key.empty())
    {
        return reply(s, 404, message(false, "unknown admin request"));
    }

    const auto it = m_book.keys.find(key);

    if (it == m_book.keys.end())
    {
        return reply(s, 404, message(false, "no such key"));
    }

    const auto removed = std::erase_if(it->second.activations,
                                       [&](const Activation& a)
                                       {
                                           return machine.empty() || a.machine == machine;
                                       });
    save();
    reply(s, 200, Json().set("ok", true).set("removed", int(removed)));
}

// ---------- HTTP ----------

void ActivationServer::reply(const ResponderPtr& s, int status, const Json& body, bool sign)
{
    const std::string raw = body.dump();
    // the body carries the client's nonce, so a signed one is of no use to anybody later
    replyRaw(s, status, sign && !m_opt.approvalKey.empty() ? proven(raw, m_opt.approvalKey) : raw,
             { { "Content-Type", "application/json" } });
}

std::string ActivationServer::proven(const std::string& text, const std::string& key) const
{
    using updraft::base::Fs;
    const auto json = Fs::readFile(m_opt.trustFile, updraft::TrustFile::kMaxBytes),
               sig = Fs::readFile(m_opt.trustFile + ".sig", updraft::Signatures::kMaxBytes);
    const auto roots = Fs::readFile(updraft::RootChain::beside(m_opt.trustFile), updraft::RootChain::kMaxBytes);
    return CarriedProof::make(DocumentKind::Activation, text, key,
                              { json.value_or(""), sig.value_or(""), roots.value_or("") });
}

void ActivationServer::replyRaw(const ResponderPtr& s, int status, std::string_view body,
                                const updraft::http::Headers& headers)
{
    s->send(status, body, headers);
}
