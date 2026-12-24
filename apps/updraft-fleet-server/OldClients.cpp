#include "OldClients.h"

#include "updraft/base/Crypto.h"
#include "updraft/model/MachineKey.h"
#include "updraft/model/SealedPost.h"

using updraft::MachineKey;
using updraft::MachineProof;
using updraft::SealedPost;
using updraft::base::Crypto;
using updraft::base::Time;
using updraft::http::HttpServer;
using updraft::http::Request;

namespace {
updraft::base::Json note(const char *code, const char *why) { return updraft::base::Json().set("ok", false).set("code", code).set("message", why); }
}

bool OldClients::start(const std::string &bind, int port, std::string *err)
{
    if (port < 0) return true;
    if (!m_signer.on()) { *err = kNeedsSigner; return false; }
    HttpServer::Options o;
    o.bindAddress = bind;
    o.port = std::uint16_t(port);
    o.maxRequest = SealedPost::kMaxBytes;
    m_http = std::make_unique<HttpServer>(o, [this](const auto &s, const auto &r) { serve(s, r); });
    return m_http->start(err);
}

void OldClients::serve(const updraft::http::ResponderPtr &s, const Request &r)
{
    if (m_updates.serve(s, r)) return;
    if (r.path != SealedPost::kPath) return s->send(404, "not found\n");
    if (r.method == "POST") return post(s, r);
    if (r.method != "GET") return s->send(405, "only GET and POST\n", {{"Allow", "GET, POST"}});
    std::string key;
    {
        const std::lock_guard lock(m_lock);
        key = m_signer.presentKey(Time::now());
    }
    if (key.empty()) return s->sendJson(503, note("no-certificate", "this server has no certificate yet"));
    s->sendJson(200, Json().set("key", Crypto::toBase64(key)), {{"Cache-Control", "no-store"}});
}

void OldClients::post(const updraft::http::ResponderPtr &s, const Request &r)
{
    std::string why, answerKey;
    const auto e = SealedPost::parse(r.body, &why);
    if (!e) return s->sendJson(400, note("malformed", why.c_str()));
    const std::lock_guard lock(m_lock);
    const auto in = SealedPost::open(*e, m_signer.agree(e->to, e->from), &answerKey);
    if (!in) return s->sendJson(400, note("sealed", "this request is not for this server's key"));

    // Whoever sealed it is who signed it: nobody passes on what another machine sent to somebody else.
    Request inner;
    inner.method = "POST";
    inner.path = in->path;
    inner.body = in->body;
    inner.peer = r.peer;
    inner.headers["authorization"] = in->authorization;
    std::string machine;
    bool own = false;
    if (in->path == "/v1/enrol") {
        const auto k = MachineKey::parse(HttpServer::parseObject(in->body).value_or(Json())["statement"].asString(), &why);
        own = k && k->key() == e->from;
    } else if (in->path == "/v1/report" || in->path == "/v1/renew") {
        const auto p = MachineProof::parse(in->authorization);
        own = p && p->by(e->from, {inner.method, inner.path, inner.body}, m_machines.realm());
        if (own) machine = p->machine;
    }
    const Answer a = own ? m_handle(inner) : Answer{401, note("wrong-key", "the request is not signed with the key it was sealed with")};
    // Not for joining, which may be sent again by anybody who recorded it.
    const std::string run = a.status == 200 && !machine.empty() ? m_machines.offerRun(machine) : std::string();
    s->sendJson(200, Json::parse(SealedPost::answer({a.status, a.body, Crypto::randomBytes(32), run}, answerKey)).value_or(Json()), {{"Cache-Control", "no-store"}});
}
