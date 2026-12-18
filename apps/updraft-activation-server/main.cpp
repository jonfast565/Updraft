// updraft-activation-server: answers `Activation` requests from installers. See ActivationServer.h for the API.
//
//   updraft-activation-server --generate-key signing.key        (prints the public key for the script's /pubkey)
//   updraft-activation-server --port 8443 --data licenses.json --signing-key signing.key --admin-token SECRET \
//                             --tls cert.pem key.pem
//
// The first line on stdout is "listening on <scheme>://<address>:<port>" (tests start it with --port 0 and read it).
#include "ActivationServer.h"

#include "updraft/core/Crypto.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFile>
#include <QSaveFile>
#include <QTextStream>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("updraft-activation-server"));
    QCommandLineParser p;
    p.setApplicationDescription(QStringLiteral("License activation server for Updraft installers"));
    p.addHelpOption();
    const QCommandLineOption bindOpt("bind", "Address to listen on (default 127.0.0.1).", "address", "127.0.0.1");
    const QCommandLineOption portOpt("port", "Port (0 = any free port).", "port", "8080");
    const QCommandLineOption dataOpt("data", "JSON file with keys and activations (created if missing).", "file");
    const QCommandLineOption keyOpt("signing-key", "Ed25519 secret key (base64) to sign answers with.", "file");
    const QCommandLineOption genOpt("generate-key", "Write a new signing key to FILE, print its public key, exit.", "file");
    const QCommandLineOption adminOpt("admin-token", "Enables the /admin API for requests with this bearer token.", "token");
    const QCommandLineOption tlsOpt("tls", "Serve HTTPS with this PEM certificate (and --tls-key).", "cert");
    const QCommandLineOption tlsKeyOpt("tls-key", "PEM private key for --tls.", "key");
    p.addOptions({bindOpt, portOpt, dataOpt, keyOpt, genOpt, adminOpt, tlsOpt, tlsKeyOpt});
    p.process(app);
    QTextStream out(stdout), err(stderr);

    if (p.isSet(genOpt)) {
        const auto kp = updraft::crypto::generateKeyPair();
        QSaveFile f(p.value(genOpt));
        if (kp.secretKey.isEmpty() || !f.open(QIODevice::WriteOnly)) { err << "cannot create " << p.value(genOpt) << '\n'; return 1; }
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        f.write(updraft::crypto::toBase64(kp.secretKey).toLatin1() + '\n');
        if (!f.commit()) { err << "cannot write " << p.value(genOpt) << '\n'; return 1; }
        out << updraft::crypto::toBase64(kp.publicKey) << '\n';
        return 0;
    }

    ActivationServer::Options o;
    o.bindAddress = p.value(bindOpt);
    bool ok = false;
    const uint port = p.value(portOpt).toUInt(&ok);
    if (!ok || port > 65535) { err << "invalid --port\n"; return 2; }
    o.port = quint16(port);
    o.dataFile = p.value(dataOpt);
    o.adminToken = p.value(adminOpt);
    if (p.isSet(tlsOpt) != p.isSet(tlsKeyOpt)) { err << "--tls and --tls-key go together\n"; return 2; }
    o.tlsCert = p.value(tlsOpt);
    o.tlsKey = p.value(tlsKeyOpt);
    if (p.isSet(keyOpt)) {
        QFile f(p.value(keyOpt));
        const auto key = f.open(QIODevice::ReadOnly) ? updraft::crypto::fromBase64(f.readAll(), 64) : std::nullopt;
        if (!key) { err << "--signing-key: not a base64 Ed25519 secret key (see --generate-key)\n"; return 2; }
        o.signingKey = *key;
    }
    ActivationServer server(o);
    QString why;
    if (!server.start(&why)) { err << "updraft-activation-server: " << why << '\n'; return 1; }
    out << "listening on " << server.scheme() << "://" << o.bindAddress << ':' << server.port() << Qt::endl;
    if (o.signingKey.isEmpty()) err << "warning: answers are not signed (--signing-key); installers with /pubkey will refuse them\n";
    if (o.adminToken.isEmpty()) err << "note: the /admin API is off (--admin-token)\n";
    return app.exec();
}
