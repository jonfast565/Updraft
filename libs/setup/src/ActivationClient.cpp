#include "updraft/setup/ActivationClient.h"

#include "updraft/core/Crypto.h"
#include "updraft/core/Platform.h"
#include "updraft/uds/SystemRules.h"

#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>

#include "updraft/io/QtHttpClient.h"
#include <QRandomGenerator>
#include <QUrl>

namespace updraft::setup {

namespace {

constexpr qint64 kMaxAnswer = 64 * 1024;

bool allowedUrl(const QUrl &u)
{
    const bool local = u.host() == u"localhost" || u.host() == u"127.0.0.1";
    return u.isValid() && !u.host().isEmpty() && (u.scheme() == u"https" || (u.scheme() == u"http" && local));
}

// Server text shown to the user: one line, no control characters, bounded.
QString cleanMessage(QString s)
{
    for (QChar &c : s)
        if (c.category() == QChar::Other_Control) c = u' ';
    s = s.simplified();
    return s.size() > 300 ? s.left(300) + QStringLiteral("…") : s;
}

ActivationOutcome outcome(ActivationOutcome::Status st, const QString &message)
{
    ActivationOutcome o;
    o.status = st;
    o.message = message;
    return o;
}

} // namespace

ActivationClient::ActivationClient(QObject *parent)
    : QObject(parent), m_nam(new QNetworkAccessManager(this)), m_http(std::make_unique<io::QtHttpClient>(m_nam))
{
}

// m_http goes first and aborts a request still running, so no answer reaches a destroyed client.
ActivationClient::~ActivationClient() = default;

QString ActivationClient::machineIdFor(const QString &product)
{
    return crypto::sha256Hex((updraft::machineId() + u'|' + product).toUtf8());
}

QString ActivationClient::keyHash(const QString &key) { return crypto::sha256Hex(key.trimmed().toUtf8()); }

QString ActivationClient::maskKey(const QString &key)
{
    const QString k = key.trimmed();
    if (k.size() < 12) return QStringLiteral("••••");
    return k.left(4) + QStringLiteral("…") + k.right(4);
}

void ActivationClient::start(const Request &r, std::function<void(const ActivationOutcome &)> done)
{
    if (auto call = std::move(m_call))
        call->abort();
    m_req = r;
    m_done = std::move(done);
    const QUrl url(r.url);
    if (!allowedUrl(url)) {
        finish(outcome(ActivationOutcome::Unreachable, QObject::tr("The activation address must use https.")));
        return;
    }
    QByteArray nonce(16, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(nonce.data()), nonce.size() / 4);
    m_nonce = QString::fromLatin1(nonce.toHex());
    const QJsonObject body = r.deactivate
        ? QJsonObject{{"product", r.product}, {"key_sha256", r.keySha256}, {"machine_id", machineIdFor(r.product)}, {"nonce", m_nonce}}
        : QJsonObject{{"product", r.product}, {"version", r.version}, {"key", r.key.trimmed()},
                      {"machine_id", machineIdFor(r.product)}, {"platform", r.platform}, {"language", r.language}, {"nonce", m_nonce}};
    io::HttpRequest req;
    req.method = "POST";
    req.url = url.toEncoded().toStdString();
    req.setHeader("Content-Type", "application/json");
    req.setHeader("User-Agent", "updraft-setup");
    req.timeoutMs = r.timeoutSec * 1000;
    req.body = QJsonDocument(body).toJson(QJsonDocument::Compact).toStdString();   // never followed elsewhere: the backend does not redirect
    m_answer = Answer{};
    io::HttpClient::Handlers h;
    h.onResponse = [this](const io::HttpResponse &resp) { m_answer.head = resp; return true; };
    h.onData = [this](std::string_view chunk) {
        m_answer.body.append(chunk.data(), qsizetype(chunk.size()));
        m_answer.tooLarge = m_answer.body.size() > kMaxAnswer;
        return !m_answer.tooLarge;
    };
    h.onDone = [this](const base::Error *e) {
        const auto call = std::move(m_call);
        finish(evaluate(e, call && call->timedOut()));
    };
    m_call = m_http->send(std::move(req), std::move(h));
}

ActivationOutcome ActivationClient::evaluate(const base::Error *error, bool timedOut) const
{
    const int status = m_answer.head.status;
    if (timedOut)
        return outcome(ActivationOutcome::Unreachable, QObject::tr("The activation server did not answer in time."));
    if (status >= 300 && status < 400)
        return outcome(ActivationOutcome::Unreachable, QObject::tr("The activation server sent the request elsewhere (HTTP %1); not followed.").arg(status));
    if (status >= 400)
        return outcome(ActivationOutcome::Unreachable, QObject::tr("The activation server reported an error (HTTP %1).").arg(status));
    if (m_answer.tooLarge) return outcome(ActivationOutcome::Untrusted, QObject::tr("The activation server's answer is too large."));
    if (error || status == 0)
        return outcome(ActivationOutcome::Unreachable,
                       QObject::tr("Couldn't reach the activation server: %1").arg(error ? QString::fromStdString(error->message) : QString()));

    const QByteArray &raw = m_answer.body;
    if (!m_req.publicKey.isEmpty()) {
        const auto pub = crypto::fromBase64(m_req.publicKey.toLatin1(), 32);
        const auto sig = crypto::fromBase64(QByteArray::fromStdString(m_answer.head.header("Updraft-Signature")), 64);
        if (!pub || !sig || !crypto::verify(raw, *sig, *pub))
            return outcome(ActivationOutcome::Untrusted, QObject::tr("The activation server's answer is not signed by the publisher."));
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &pe);
    const QJsonObject o = doc.object();
    if (pe.error != QJsonParseError::NoError || !doc.isObject() || !o.value(u"ok").isBool())
        return outcome(ActivationOutcome::Untrusted, QObject::tr("The activation server's answer could not be read."));
    if (o.value(u"nonce").toString() != m_nonce)
        return outcome(ActivationOutcome::Untrusted, QObject::tr("The activation server's answer does not belong to this request."));
    const QString message = cleanMessage(o.value(u"message").toString());
    if (!o.value(u"ok").toBool())
        return outcome(ActivationOutcome::Rejected, message.isEmpty() ? QObject::tr("The license key was not accepted.") : message);

    ActivationOutcome ok = outcome(ActivationOutcome::Approved, message);
    const QJsonObject values = o.value(u"values").toObject();
    for (auto it = values.begin(); it != values.end(); ++it) {
        const QString name = it.key().toUpper();
        if (!m_req.outVars.contains(name)) continue;   // only what the script asked for
        const QString v = it.value().isDouble() ? QString::number(it.value().toDouble()) : it.value().toString();
        if (uds::SystemRules::hasControlChars(v.toStdString()) || v.size() > 4096)
            return outcome(ActivationOutcome::Untrusted, QObject::tr("The activation server sent an unusable value for %1.").arg(name));
        ok.values.insert(name, v);
    }
    return ok;
}

void ActivationClient::finish(const ActivationOutcome &o)
{
    auto done = std::move(m_done);
    m_done = nullptr;
    if (done) done(o);
}

ActivationOutcome ActivationClient::run(const Request &r)
{
    ActivationClient c;
    ActivationOutcome result;
    bool finished = false;
    QEventLoop loop;
    c.start(r, [&](const ActivationOutcome &o) {
        result = o;
        finished = true;
        loop.quit();
    });
    if (!finished) loop.exec();
    return result;
}

} // namespace updraft::setup
