#pragma once
// A license activation server for installers built with `Activation` (see docs/uds-grammar.md, "License activation").
// Plain Qt (QTcpServer / QSslServer) with a small HTTP/1.1 layer, so the test faults below are exact: a stalled answer,
// a dropped connection, a broken body.
//
//   POST /v1/activate                          the installers' endpoint
//   POST /v1/deactivate                        uninstall frees a seat {product, key_sha256, machine_id, nonce}
//   GET  /health
//   admin (Authorization: Bearer <admin token>):
//   GET    /admin/keys                          list keys (with their activations)
//   POST   /admin/keys                          add or replace {key, edition, seats, expires, product, values}
//   DELETE /admin/keys/KEY                      remove a key and its activations
//   POST   /admin/keys/KEY/revoke               keep the key, refuse it from now on
//   GET    /admin/activations[/KEY]             list activations
//   DELETE /admin/activations/KEY[/MACHINE]     remove activations (frees seats)
//   POST   /admin/fault {mode, ms, count}       misbehave on the next activation requests (tests)
//   POST   /admin/reset                         forget all keys, activations and faults
#include "updraft/httpserver/HttpServer.h"
#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QString>
#include <memory>

class QTcpServer;

struct Activation {
    QString machine, product, version, platform;
    QDateTime when;
};

struct LicenseKey {
    QString key, edition, product;   // product: "" = any product
    int seats = 1;
    QDate expires;                   // invalid = never
    bool revoked = false;
    QJsonObject values;              // extra values handed to the installer
    QList<Activation> activations;
};

using HttpRequest = updraft::http::Request;

class ActivationServer : public QObject {
    Q_OBJECT
public:
    struct Options {
        QString bindAddress = QStringLiteral("127.0.0.1");
        quint16 port = 0;                 // 0 = any free port
        QString dataFile;                 // "" = in memory only
        QByteArray signingKey;            // raw 64-byte Ed25519 secret key; empty = answers are not signed
        QString adminToken;               // "" = no admin API
        QString tlsCert, tlsKey;          // PEM files: serve HTTPS
    };
    explicit ActivationServer(Options o, QObject *parent = nullptr);
    ~ActivationServer() override;
    bool start(QString *err);
    quint16 port() const;
    QString scheme() const { return m_opt.tlsCert.isEmpty() ? QStringLiteral("http") : QStringLiteral("https"); }

private:
    enum class Fault { None, Reject, Delay, Drop, Http500, Garbage, BadSignature };

    void handle(const updraft::http::ResponderPtr &s, const HttpRequest &r);
    void activate(const updraft::http::ResponderPtr &s, const HttpRequest &r, bool applyFault = true);
    void deactivate(const updraft::http::ResponderPtr &s, const HttpRequest &r);
    void admin(const updraft::http::ResponderPtr &s, const HttpRequest &r);
    void reply(const updraft::http::ResponderPtr &s, int status, const QJsonObject &body, bool sign = false);
    void replyRaw(const updraft::http::ResponderPtr &s, int status, const QByteArray &body, const QList<QPair<QByteArray, QByteArray>> &headers = {});
    bool load(QString *err);
    void save();
    QJsonObject keyJson(const LicenseKey &k) const;

    Options m_opt;
    std::unique_ptr<updraft::http::HttpServer> m_server;
    QMap<QString, LicenseKey> m_keys;
    Fault m_fault = Fault::None;
    int m_faultMs = 0;
    int m_faultCount = -1;   // -1 = until changed
};
