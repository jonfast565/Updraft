#include "OldClients.h"

#include "updraft/base/Crypto.h"
#include "updraft/discover/FleetPapers.h"
#include "updraft/model/MachineKey.h"
#include "updraft/model/MachineProof.h"
#include "updraft/model/SealedPost.h"

using updraft::MachineKey;
using updraft::MachineProof;
using updraft::SealedPost;
using updraft::base::Crypto;
using updraft::base::Time;
using updraft::http::HttpServer;
using updraft::http::Request;

namespace
{

constexpr const char* kLive = "/v1/live";

void seal(const updraft::http::ResponderPtr& s, int status, updraft::base::Json body, const std::string& run,
          const std::string& answerKey)
{
    s->sendJson(200,
                updraft::base::Json::parse(
                    SealedPost::answer({ status, std::move(body), Crypto::randomBytes(32), run }, answerKey))
                    .value_or(updraft::base::Json()),
                { { "Cache-Control", "no-store" } });
}

}

updraft::base::Json OldClients::note(const char* code, const char* why)
{
    return updraft::base::Json().set("ok", false).set("code", code).set("message", why);
}

bool OldClients::start(const std::string& bind, int port, const updraft::http::TrustedProxies& proxies,
                       std::string* err)
{
    if (port < 0)
    {
        return true;
    }

    if (!m_approver.on())
    {
        *err = kNeedsApprover;

        return false;
    }

    HttpServer::Options options;
    options.bindAddress = bind;
    options.port = std::uint16_t(port);
    options.maxRequest = SealedPost::kMaxBytes;
    options.proxies = proxies;

    const auto onRequest = [this](const auto& s, const auto& r)
    {
        serve(s, r);
    };

    m_http = std::make_unique<HttpServer>(options, onRequest);
    return m_http->start(err);
}

void OldClients::serve(const updraft::http::ResponderPtr& s, const Request& r)
{
    if (m_updates.serve(s, r))
    {
        return;
    }

    if (r.path == updraft::discover::FleetPapers::kPath && r.method == "POST")
    {
        // Not sealed: who asks knows no key yet to seal it for, and what comes back proves itself.
        const std::lock_guard lock(m_lock);
        const Answer papers = m_handle(r);

        return s->sendJson(papers.status, papers.body, { { "Cache-Control", "no-store" } });
    }

    if (r.path != SealedPost::kPath)
    {
        return s->send(404, "not found\n");
    }

    if (r.method == "POST")
    {
        return post(s, r);
    }

    if (r.method != "GET")
    {
        return s->send(405, "only GET and POST\n", { { "Allow", "GET, POST" } });
    }

    std::string key;

    {
        const std::lock_guard lock(m_lock);

        key = m_approver.present().key;
    }

    s->sendJson(200, Json().set("key", Crypto::toBase64(key)), { { "Cache-Control", "no-store" } });
}

void OldClients::post(const updraft::http::ResponderPtr& s, const Request& r)
{
    std::string why;
    std::string answerKey;
    const auto post = SealedPost::parse(r.body, &why);

    if (!post)
    {
        return s->sendJson(400, note("malformed", why.c_str()));
    }

    const std::lock_guard lock(m_lock);
    const auto in = SealedPost::open(*post, m_approver.agree(post->to, post->from), &answerKey);

    if (!in)
    {
        return s->sendJson(400, note("sealed", "this request is not for this server's key"));
    }

    // Whoever sealed it is who signed it: nobody passes on what another machine sent to somebody else.
    Request inner;
    inner.method = "POST";
    inner.path = in->path;
    inner.body = in->body;
    inner.peer = r.peer;
    inner.client = r.client;
    inner.headers["authorization"] = in->authorization;
    std::string machine;
    bool own = false;

    if (in->path == "/v1/enroll")
    {
        const auto key =
            MachineKey::parse(HttpServer::parseObject(in->body).value_or(Json())["statement"].asString(), &why);

        own = key && key->key() == post->from;
    }
    else if (in->path == "/v1/report" || in->path == "/v1/renew" || in->path == kLive ||
             FilesApi::isMachines(in->path) || updraft::desk_relay::RelayPath::parse(in->path))
    {
        const auto proof = MachineProof::parse(in->authorization);

        own = proof && proof->by(post->from, { inner.method, inner.path, inner.body }, m_machines.realm());

        if (own)
        {
            machine = proof->machine;
        }
    }

    if (own && updraft::desk_relay::RelayPath::parse(in->path))
    {
        return share(s, inner, answerKey);
    }

    if (own && in->path == kLive)
    {
        return live(s, inner, answerKey);
    }

    if (own && FilesApi::isMachines(in->path))
    {
        return files(s, std::move(inner), answerKey);
    }

    const Answer answer =
        own ? m_handle(inner)
            : Answer{ 401, note("wrong-key", "the request is not signed with the key it was sealed with") };

    // Not for joining, which may be sent again by anybody who recorded it.
    const std::string run = answer.status == 200 && !machine.empty() ? m_machines.offerRun(machine) : std::string();

    seal(s, answer.status, answer.body, run, answerKey);
}

// Under the lock, but the answer may come later without it. It offers no new run: these come several a second, and the
// machine would have to write each one to its disk.
void OldClients::share(const updraft::http::ResponderPtr& s, const Request& inner, const std::string& answerKey)
{
    const auto path = updraft::desk_relay::RelayPath::parse(inner.path);

    const auto who = m_machines.admit(inner, Time::now());
    if (who.machine.empty() || !path->agent)
    {
        return seal(s, who.machine.empty() ? who.answer.status : 404, who.answer.body, {}, answerKey);
    }

    auto count = [s, answerKey](int status, Json body)
    {
        seal(s, status, std::move(body), {}, answerKey);
    };

    m_desk.exchange(path->session, HttpServer::parseObject(inner.body).value_or(Json()), std::move(count));
}

void OldClients::live(const updraft::http::ResponderPtr& s, const Request& inner, const std::string& answerKey)
{
    const auto who = m_machines.admit(inner, Time::now());

    if (who.machine.empty())
    {
        return seal(s, who.answer.status, who.answer.body, {}, answerKey);
    }

    Json told = m_live.asked(who.machine, HttpServer::parseObject(inner.body).value_or(Json()));

    if (told.isNull())
    {
        return seal(s, 403, note("not-open", "this machine hears nothing here"), {}, answerKey);
    }

    seal(s, 200, std::move(told), {}, answerKey);
}

// What is bytes elsewhere is {"bytes": base64} here, both ways. No new run, as above.
void OldClients::files(const updraft::http::ResponderPtr& s, Request inner, const std::string& answerKey)
{
    const auto who = m_machines.admit(inner, Time::now());

    if (who.machine.empty())
    {
        return seal(s, who.answer.status, who.answer.body, {}, answerKey);
    }

    const Json body = HttpServer::parseObject(inner.body).value_or(Json());
    if (const auto bytes = Crypto::fromBase64Up(body["bytes"].asString(), SealedPost::kMaxBytes);
        !body["bytes"].isNull())
    {
        inner.body = *bytes;
    }

    auto told = m_files.tell(inner, who.machine);

    if (!told.bytes.empty())
    {
        told.body = Json().set("bytes", Crypto::toBase64(told.bytes));
    }

    seal(s, told.status, std::move(told.body), {}, answerKey);
}
