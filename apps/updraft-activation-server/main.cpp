// updraft-activation-server: answers `Activation` requests from installers. See ActivationServer.h for the API. Links no Qt.
//
//   updraft-activation-server --generate-key signing.key        (prints the public key for the script's /pubkey)
//   updraft-activation-server --port 8443 --data licenses.json --signing-key signing.key --admin-token SECRET \
//                             --tls cert.pem --tls-key key.pem
//
// The first line on stdout is "listening on <scheme>://<address>:<port>" (tests start it with --port 0 and read it).
// SIGINT or SIGTERM stops it cleanly.
#include "ActivationServer.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/io/Termination.h"
#include "updraft/keys/SigningKey.h"

#include <cstdlib>
#include <iostream>

using updraft::base::CommandLine;
using updraft::base::Crypto;
using updraft::base::Fs;

class ActivationServerMain {
public:
    static CommandLine commandLine()
    {
        CommandLine c("updraft-activation-server", "License activation server for Updraft installers");
        c.add({"bind", "address", "Address to listen on (default 127.0.0.1).", "127.0.0.1"})
            .add({"port", "port", "Port (0 = any free port).", "8080"})
            .add({"data", "file", "JSON file with keys and activations (created if missing).", ""})
            .add({"signing-key", "file", "Ed25519 secret key (base64) to sign answers with.", ""})
            .add({"generate-key", "file", "Write a new signing key to FILE, print its public key, exit.", ""})
            .add({"admin-token", "token", "Enables the /admin API for requests with this bearer token.", ""})
            .add({"tls", "cert", "Serve HTTPS with this PEM certificate (and --tls-key).", ""})
            .add({"tls-key", "key", "PEM private key for --tls.", ""});
        return c;
    }

    // A new key pair: the secret key (base64) into a 0600 file, the public key on stdout.
    static int generateKey(const std::string &file)
    {
        const auto kp = Crypto::generateKeyPair();
        std::string why;
        if (kp.secretKey.empty() || !Fs::writeFileAtomic(file, Crypto::toBase64(kp.secretKey) + "\n", &why)) {
            std::cerr << "cannot create " << file << (why.empty() ? "" : ": " + why) << '\n';
            return 1;
        }
        std::cout << Crypto::toBase64(kp.publicKey) << '\n';
        return 0;
    }

    static bool options(const CommandLine &c, ActivationServer::Options *o, std::string *err)
    {
        const std::string port = c.value("port");
        char *end = nullptr;
        const unsigned long n = std::strtoul(port.c_str(), &end, 10);
        if (port.empty() || *end != '\0' || n > 65535) { *err = "invalid --port"; return false; }
        if (c.isSet("tls") != c.isSet("tls-key")) { *err = "--tls and --tls-key go together"; return false; }
        o->bindAddress = c.value("bind");
        o->port = std::uint16_t(n);
        o->dataFile = c.value("data");
        o->adminToken = c.value("admin-token");
        o->tlsCert = c.value("tls");
        o->tlsKey = c.value("tls-key");
        if (!c.isSet("signing-key")) return true;
        const auto key = updraft::keys::SigningKey::load(updraft::keys::KeyRef::file(c.value("signing-key")));   // a server's own key: never one saved for a person
        if (!key.ok()) { *err = "--signing-key: not a base64 Ed25519 secret key (see --generate-key)"; return false; }
        o->signingKey = key.key;
        return true;
    }
};

int main(int argc, char **argv)
{
    updraft::io::Termination::block();   // before the server threads start
    CommandLine c = ActivationServerMain::commandLine();
    ActivationServer::Options o;
    std::string why;
    if (!c.parse(argc, argv, &why)) {
        std::cerr << "error: " << why << " (see --help)\n";
        return 2;
    }
    if (c.helpRequested()) {
        std::cout << c.helpText();
        return 0;
    }
    if (c.isSet("generate-key")) return ActivationServerMain::generateKey(c.value("generate-key"));
    if (!ActivationServerMain::options(c, &o, &why)) {
        std::cerr << "error: " << why << '\n';
        return 2;
    }
    ActivationServer server(o);
    if (!server.start(&why)) { std::cerr << "updraft-activation-server: " << why << '\n'; return 1; }
    std::cout << "listening on " << server.scheme() << "://" << o.bindAddress << ':' << server.port() << std::endl;
    if (o.signingKey.empty()) std::cerr << "warning: answers are not signed (--signing-key); installers with /pubkey will refuse them\n";
    if (o.adminToken.empty()) std::cerr << "note: the /admin API is off (--admin-token)\n";
    updraft::io::Termination::wait();
    return 0;
}
