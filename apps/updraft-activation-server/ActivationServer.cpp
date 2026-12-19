#include "ActivationServer.h"

#include "updraft/core/Crypto.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QSaveFile>
#include <QTimer>
#include <QUrl>

namespace {

QJsonObject parseObject(const QByteArray &body, bool *ok)
{
    QJsonParseError e;
    const QJsonDocument d = QJsonDocument::fromJson(body, &e);
    *ok = e.error == QJsonParseError::NoError && d.isObject();
    return *ok ? d.object() : QJsonObject{};
}

} // namespace

ActivationServer::ActivationServer(Options o, QObject *parent) : QObject(parent), m_opt(std::move(o)) {}
ActivationServer::~ActivationServer()
{
    m_server.reset();   // joins the server thread while this object is still whole
}

quint16 ActivationServer::port() const { return m_server ? m_server->port() : 0; }

bool ActivationServer::start(QString *err)
{
    if (!load(err)) return false;
    updraft::http::HttpServer::Options ho;
    ho.bindAddress = m_opt.bindAddress.toStdString();
    ho.port = m_opt.port;
    ho.tlsCert = m_opt.tlsCert.toStdString();
    ho.tlsKey = m_opt.tlsKey.toStdString();
    // Plain HTTP calls the handler on the server's own thread: answer on this object's (Qt) thread, where its keys,
    // faults and timers live. Responders may answer from any thread.
    m_server = std::make_unique<updraft::http::HttpServer>(ho, [this](const updraft::http::ResponderPtr &s, const HttpRequest &r) {
        QMetaObject::invokeMethod(this, [this, s, r] { handle(s, r); });
    });
    std::string why;
    if (m_server->start(&why)) return true;
    *err = QString::fromStdString(why);
    return false;
}

void ActivationServer::handle(const updraft::http::ResponderPtr &s, const HttpRequest &r)
{
    if (r.path == "/v1/activate") {
        if (r.method != "POST") { reply(s, 405, {{"ok", false}, {"message", "use POST"}}); return; }
        activate(s, r);
        return;
    }
    if (r.path == "/v1/deactivate") {
        if (r.method != "POST") { reply(s, 405, {{"ok", false}, {"message", "use POST"}}); return; }
        deactivate(s, r);
        return;
    }
    if (r.path == "/health") { reply(s, 200, {{"ok", true}}); return; }
    if (r.path.rfind("/admin/", 0) == 0) { admin(s, r); return; }
    reply(s, 404, {{"ok", false}, {"message", "not found"}});
}

// ---------- the installers' endpoint ----------

void ActivationServer::activate(const updraft::http::ResponderPtr &s, const HttpRequest &r, bool applyFault)
{
    Fault fault = applyFault ? m_fault : Fault::None;
    if (applyFault && m_faultCount > 0 && --m_faultCount == 0) m_fault = Fault::None;
    switch (fault) {
    case Fault::Drop: s->abort(); return;
    case Fault::Http500: replyRaw(s, 500, "internal error"); return;
    case Fault::Garbage: replyRaw(s, 200, "{\"ok\": tru", {{"Content-Type", "application/json"}}); return;
    case Fault::Delay: {
        // answer normally, but late (after the client's timeout, in the tests); the client may have gone by then
        QTimer::singleShot(m_faultMs, this, [this, s, r] {
            if (s->connected()) activate(s, r, false);
        });
        return;
    }
    default: break;
    }

    bool ok = false;
    const QJsonObject req = parseObject(QByteArray::fromStdString(r.body), &ok);
    const QString nonce = req.value(u"nonce").toString();
    auto answer = [&](bool approved, const QString &message, const QJsonObject &values = {}) {
        QJsonObject o{{"ok", approved}, {"message", message}, {"nonce", nonce}};
        if (approved) o.insert(QStringLiteral("values"), values);
        reply(s, 200, o, true);
    };
    if (!ok || req.value(u"key").toString().isEmpty() || req.value(u"machine_id").toString().isEmpty() || nonce.isEmpty()) {
        reply(s, 400, {{"ok", false}, {"message", "bad request"}});
        return;
    }
    if (fault == Fault::Reject) { answer(false, QStringLiteral("This license key is not valid.")); return; }

    const QString keyText = req.value(u"key").toString().trimmed();
    auto it = m_keys.find(keyText);
    const QString product = req.value(u"product").toString();
    if (it == m_keys.end() || (!it->product.isEmpty() && it->product != product)) { answer(false, QStringLiteral("This license key is not valid.")); return; }
    LicenseKey &k = *it;
    if (k.revoked) { answer(false, QStringLiteral("This license key has been revoked.")); return; }
    if (k.expires.isValid() && k.expires < QDate::currentDate()) { answer(false, QStringLiteral("This license key expired on %1.").arg(k.expires.toString(Qt::ISODate))); return; }
    const QString machine = req.value(u"machine_id").toString();
    const bool known = std::any_of(k.activations.cbegin(), k.activations.cend(), [&](const Activation &a) { return a.machine == machine; });
    if (!known) {
        if (k.activations.size() >= k.seats) {
            answer(false, QStringLiteral("All %1 activations of this license key are in use. Deactivate another computer first.").arg(k.seats));
            return;
        }
        k.activations << Activation{machine, product, req.value(u"version").toString(), req.value(u"platform").toString(), QDateTime::currentDateTimeUtc()};
        save();
    }
    QJsonObject values = k.values;
    values.insert(QStringLiteral("EDITION"), k.edition);
    values.insert(QStringLiteral("SEATS"), QString::number(k.seats));
    if (k.expires.isValid()) values.insert(QStringLiteral("EXPIRES"), k.expires.toString(Qt::ISODate));
    if (fault == Fault::BadSignature) {
        const QByteArray body = QJsonDocument(QJsonObject{{"ok", true}, {"message", "Activated."}, {"nonce", nonce}, {"values", values}}).toJson(QJsonDocument::Compact);
        replyRaw(s, 200, body, {{"Content-Type", "application/json"}, {"Updraft-Signature", QByteArray(88, 'A')}});
        return;
    }
    answer(true, known ? QStringLiteral("Already activated on this computer.") : QStringLiteral("Activated."), values);
}

// Frees the seat a computer holds. The key is identified by its SHA-256 (installers never keep the key itself).
// Idempotent: a computer that holds no seat gets "ok" too.
void ActivationServer::deactivate(const updraft::http::ResponderPtr &s, const HttpRequest &r)
{
    if (m_fault == Fault::Drop) { s->abort(); return; }
    if (m_fault == Fault::Http500) { replyRaw(s, 500, "internal error"); return; }
    bool ok = false;
    const QJsonObject req = parseObject(QByteArray::fromStdString(r.body), &ok);
    const QString nonce = req.value(u"nonce").toString(), hash = req.value(u"key_sha256").toString().toLower();
    const QString machine = req.value(u"machine_id").toString();
    if (!ok || hash.isEmpty() || machine.isEmpty() || nonce.isEmpty()) { reply(s, 400, {{"ok", false}, {"message", "bad request"}}); return; }
    for (LicenseKey &k : m_keys) {
        if (updraft::crypto::sha256Hex(k.key.toUtf8()) != hash) continue;
        const qsizetype removed = k.activations.removeIf([&](const Activation &a) { return a.machine == machine; });
        if (removed) save();
        reply(s, 200, {{"ok", true}, {"message", removed ? "Seat freed." : "This computer held no seat."}, {"nonce", nonce}}, true);
        return;
    }
    reply(s, 200, {{"ok", false}, {"message", "This license key is not valid."}, {"nonce", nonce}}, true);
}

// ---------- admin / test API ----------

QJsonObject ActivationServer::keyJson(const LicenseKey &k) const
{
    QJsonArray acts;
    for (const Activation &a : k.activations)
        acts.append(QJsonObject{{"machine", a.machine}, {"product", a.product}, {"version", a.version}, {"platform", a.platform},
                                {"when", a.when.toString(Qt::ISODate)}});
    return {{"key", k.key}, {"edition", k.edition}, {"product", k.product}, {"seats", k.seats},
            {"expires", k.expires.isValid() ? k.expires.toString(Qt::ISODate) : QString()}, {"revoked", k.revoked},
            {"values", k.values}, {"activations", acts}};
}

void ActivationServer::admin(const updraft::http::ResponderPtr &s, const HttpRequest &r)
{
    if (!updraft::http::HttpServer::bearerMatches(r, m_opt.adminToken.toStdString())) {
        reply(s, 401, {{"ok", false}, {"message", "admin token required"}});
        return;
    }
    const QStringList parts = QString::fromStdString(r.path).split(u'/', Qt::SkipEmptyParts);   // admin, keys, KEY, revoke
    const QString what = parts.value(1);
    bool ok = true;
    if (what == u"reset" && r.method == "POST") {
        m_keys.clear();
        m_fault = Fault::None;
        m_faultCount = -1;
        save();
        reply(s, 200, {{"ok", true}});
        return;
    }
    if (what == u"fault" && r.method == "POST") {
        const QJsonObject o = parseObject(QByteArray::fromStdString(r.body), &ok);
        static const QMap<QString, Fault> modes = {{"none", Fault::None}, {"reject", Fault::Reject}, {"delay", Fault::Delay}, {"drop", Fault::Drop},
                                                   {"http500", Fault::Http500}, {"garbage", Fault::Garbage}, {"badsig", Fault::BadSignature}};
        const QString mode = o.value(u"mode").toString();
        if (!ok || !modes.contains(mode)) { reply(s, 400, {{"ok", false}, {"message", "mode: none|reject|delay|drop|http500|garbage|badsig"}}); return; }
        m_fault = modes.value(mode);
        m_faultMs = o.value(u"ms").toInt(5000);
        m_faultCount = o.value(u"count").toInt(-1);
        reply(s, 200, {{"ok", true}, {"mode", mode}});
        return;
    }
    if (what == u"keys") {
        const QString key = parts.value(2);
        if (r.method == "GET" && key.isEmpty()) {
            QJsonArray a;
            for (const LicenseKey &k : std::as_const(m_keys)) a.append(keyJson(k));
            reply(s, 200, {{"ok", true}, {"keys", a}});
            return;
        }
        if (r.method == "POST" && key.isEmpty()) {
            const QJsonObject o = parseObject(QByteArray::fromStdString(r.body), &ok);
            LicenseKey k;
            k.key = o.value(u"key").toString().trimmed();
            k.edition = o.value(u"edition").toString(QStringLiteral("standard"));
            k.product = o.value(u"product").toString();
            k.seats = o.value(u"seats").toInt(1);
            k.values = o.value(u"values").toObject();
            if (!o.value(u"expires").toString().isEmpty()) k.expires = QDate::fromString(o.value(u"expires").toString(), Qt::ISODate);
            if (!ok || k.key.isEmpty() || k.seats < 1 || (!o.value(u"expires").toString().isEmpty() && !k.expires.isValid())) {
                reply(s, 400, {{"ok", false}, {"message", "need {key, edition?, seats>=1?, expires YYYY-MM-DD?, product?, values?}"}});
                return;
            }
            if (m_keys.contains(k.key)) k.activations = m_keys.value(k.key).activations;   // replacing keeps its activations
            m_keys.insert(k.key, k);
            save();
            reply(s, 201, {{"ok", true}, {"key", keyJson(k)}});
            return;
        }
        if (!m_keys.contains(key)) { reply(s, 404, {{"ok", false}, {"message", "no such key"}}); return; }
        if (r.method == "GET" && parts.size() == 3) { reply(s, 200, {{"ok", true}, {"key", keyJson(m_keys.value(key))}}); return; }
        if (r.method == "DELETE" && parts.size() == 3) { m_keys.remove(key); save(); reply(s, 200, {{"ok", true}}); return; }
        if (r.method == "POST" && parts.value(3) == u"revoke") { m_keys[key].revoked = true; save(); reply(s, 200, {{"ok", true}}); return; }
    }
    if (what == u"activations") {
        const QString key = parts.value(2), machine = parts.value(3);
        if (r.method == "GET") {
            QJsonArray a;
            for (const LicenseKey &k : std::as_const(m_keys)) {
                if (!key.isEmpty() && k.key != key) continue;
                for (const QJsonValue &v : keyJson(k).value(u"activations").toArray()) {
                    QJsonObject o = v.toObject();
                    o.insert(QStringLiteral("key"), k.key);
                    a.append(o);
                }
            }
            reply(s, 200, {{"ok", true}, {"activations", a}});
            return;
        }
        if (r.method == "DELETE" && !key.isEmpty()) {
            if (!m_keys.contains(key)) { reply(s, 404, {{"ok", false}, {"message", "no such key"}}); return; }
            auto &acts = m_keys[key].activations;
            const qsizetype before = acts.size();
            acts.removeIf([&](const Activation &a) { return machine.isEmpty() || a.machine == machine; });
            save();
            reply(s, 200, {{"ok", true}, {"removed", int(before - acts.size())}});
            return;
        }
    }
    reply(s, 404, {{"ok", false}, {"message", "unknown admin request"}});
}

// ---------- HTTP ----------

void ActivationServer::reply(const updraft::http::ResponderPtr &s, int status, const QJsonObject &body, bool sign)
{
    const QByteArray raw = QJsonDocument(body).toJson(QJsonDocument::Compact);
    QList<QPair<QByteArray, QByteArray>> headers{{"Content-Type", "application/json"}};
    // the signature covers the exact bytes sent (the body carries the client's nonce, so it cannot be replayed)
    if (sign && !m_opt.signingKey.isEmpty())
        headers.append({"Updraft-Signature", updraft::crypto::toBase64(updraft::crypto::sign(raw, m_opt.signingKey)).toLatin1()});
    replyRaw(s, status, raw, headers);
}

void ActivationServer::replyRaw(const updraft::http::ResponderPtr &s, int status, const QByteArray &body, const QList<QPair<QByteArray, QByteArray>> &headers)
{
    updraft::http::Headers h;
    for (const auto &[k, v] : headers) h.emplace_back(k.toStdString(), v.toStdString());
    s->send(status, std::string_view(body.constData(), std::size_t(body.size())), h);
}

// ---------- state ----------

bool ActivationServer::load(QString *err)
{
    if (m_opt.dataFile.isEmpty()) return true;
    QFile f(m_opt.dataFile);
    if (!f.exists()) return true;
    if (!f.open(QIODevice::ReadOnly)) { *err = QStringLiteral("cannot read %1").arg(m_opt.dataFile); return false; }
    bool ok = false;
    const QJsonObject root = parseObject(f.readAll(), &ok);
    if (!ok) { *err = QStringLiteral("%1 is not valid JSON").arg(m_opt.dataFile); return false; }
    for (const QJsonValue &v : root.value(u"keys").toArray()) {
        const QJsonObject o = v.toObject();
        LicenseKey k;
        k.key = o.value(u"key").toString();
        k.edition = o.value(u"edition").toString();
        k.product = o.value(u"product").toString();
        k.seats = o.value(u"seats").toInt(1);
        k.expires = QDate::fromString(o.value(u"expires").toString(), Qt::ISODate);
        k.revoked = o.value(u"revoked").toBool();
        k.values = o.value(u"values").toObject();
        for (const QJsonValue &av : o.value(u"activations").toArray()) {
            const QJsonObject a = av.toObject();
            k.activations << Activation{a.value(u"machine").toString(), a.value(u"product").toString(), a.value(u"version").toString(),
                                        a.value(u"platform").toString(), QDateTime::fromString(a.value(u"when").toString(), Qt::ISODate)};
        }
        if (!k.key.isEmpty()) m_keys.insert(k.key, k);
    }
    return true;
}

void ActivationServer::save()
{
    if (m_opt.dataFile.isEmpty()) return;
    QJsonArray keys;
    for (const LicenseKey &k : std::as_const(m_keys)) keys.append(keyJson(k));
    QSaveFile f(m_opt.dataFile);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{"keys", keys}}).toJson());
    f.commit();
}
