#pragma once
#include "updraft/io/Http.h"
#include <memory>
#include "updraft/setup/Export.h"

#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>

class QNetworkAccessManager;

namespace updraft::setup {

// What the publisher's activation server said about a license key.
struct UPDRAFT_SETUP_EXPORT ActivationOutcome {
    enum Status {
        Approved,      // ok: install, with `values` for the script's /out variables
        Rejected,      // the server refused the key (message says why)
        Unreachable,   // no answer: network, timeout, HTTP error
        Untrusted,     // an answer that cannot be used: unreadable, not for this request, or a bad signature
    };
    Status status = Unreachable;
    QString message;                  // for the user
    QMap<QString, QString> values;    // only the script's /out variables
};

// One request to an activation server (protocol: docs/uds-grammar.md, "License activation"):
//   POST {product, version, key, machine_id, platform, language, nonce} as JSON
//   200  {ok, message, nonce, values:{NAME: value}}, signed with Ed25519 over the exact body bytes in the
//        Updraft-Signature header (checked when the script gives /pubkey)
// The answer must repeat the request's random nonce, so a recorded answer cannot be replayed.
class UPDRAFT_SETUP_EXPORT ActivationClient : public QObject {
public:
    struct Request {
        QString url, product, version, key, platform, language;
        QString publicKey;           // base64 Ed25519; "" = answers are not signature-checked
        QStringList outVars;         // the values the script accepts
        int timeoutSec = 20;
        // Deactivation (uninstall): url is the /deactivate address, and the key is identified only by its SHA-256
        // (the install record never keeps the key itself).
        bool deactivate = false;
        QString keySha256;
    };

    explicit ActivationClient(QObject *parent = nullptr);
    ~ActivationClient() override;
    // Asynchronous: `done` is called once, on this object's thread. A request already running is abandoned.
    void start(const Request &r, std::function<void(const ActivationOutcome &)> done);
    bool running() const { return m_call != nullptr; }
    // Blocking (silent installs): runs an event loop until the answer or the timeout.
    static ActivationOutcome run(const Request &r);

    // The machine id sent to the server: per product, so ids cannot be matched across products.
    static QString machineIdFor(const QString &product);
    // "ABCD…WXYZ": how a key appears in logs.
    static QString maskKey(const QString &key);
    static QString keyHash(const QString &key);   // what the record keeps and deactivation sends

private:
    void finish(const ActivationOutcome &o);
    // What came back: the response head and at most kMaxAnswer bytes of body (more and it stops reading).
    struct Answer {
        io::HttpResponse head;
        QByteArray body;
        bool tooLarge = false;
    };
    ActivationOutcome evaluate(const base::Error *error, bool timedOut) const;

    QNetworkAccessManager *m_nam;               // child of this object
    std::unique_ptr<io::HttpClient> m_http;     // on m_nam
    std::shared_ptr<io::HttpCall> m_call;       // the request running, if any
    Answer m_answer;
    Request m_req;
    QString m_nonce;
    std::function<void(const ActivationOutcome &)> m_done;
};

} // namespace updraft::setup
