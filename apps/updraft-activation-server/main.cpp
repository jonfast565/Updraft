// updraft-activation-server: answers `Activation` requests from installers. See ActivationServer.h for the API. Links no Qt.
//
//   updraft-activation-server --port 8443 --data licenses.json --approval-key approval.key --trust trust.json --root root.pem \
//                             --admin-token-file FILE --tls cert.pem --tls-key key.pem
//
// approval.key: updraftctl cert request licences --key-out approval.key --out licences.csr, then on the computer with the root:
// updraftctl cert issue licences.csr --fingerprint ... --service --may activation
//
// The first line on stdout is "listening on <scheme>://<address>:<port>" (tests start it with --port 0 and read it).
// SIGINT or SIGTERM stops it cleanly.
#include "ActivationServer.h"
#include "updraft/base/SecretPrompt.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/io/Termination.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/model/Trust.h"

#include <cstdlib>
#include <iostream>

using updraft::base::CommandLine;
using updraft::base::Fs;

class ActivationServerMain
{
public:
    static CommandLine commandLine()
    {
        CommandLine c("updraft-activation-server", "License activation server for Updraft installers");
        c.sayVersion();
        c.add({ "bind", "address", "Address to listen on (default 127.0.0.1).", "127.0.0.1" })
            .add({ "port", "port", "Port (0 = any free port).", "8080" })
            .add({ "data", "file", "JSON file with keys and activations (created if missing).", "" })
            .add(
            {
                "approval-key", "file",
                "Secret key of a service account with the right `activation`, to approve answers with.", ""
            })
            .add(
                {
                    "trust", "file",
                    "With --approval-key: the published trust.json that lists the account, with trust.json.sig beside it.",
                    ""
                })
            .add({ "root", "file", "With --approval-key: the root certificate built into the installers.", "" })
            .add(
            {
                "admin-token-file", "file",
                "Enables the /admin API for requests with the bearer token in this file (- = standard input).", ""
            })
            .add({ "tls", "cert", "Serve HTTPS with this PEM certificate (and --tls-key).", "" })
            .add({ "tls-key", "key", "PEM private key for --tls.", "" });
        return c;
    }

    static bool options(const CommandLine& c, ActivationServer::Options* o, std::string* err)
    {
        const std::string port = c.value("port");
        char* end = nullptr;
        const unsigned long n = std::strtoul(port.c_str(), &end, 10);

        if (port.empty() || *end != '\0' || n > 65535)
        {
            *err = "invalid --port";
            return false;
        }

        if (c.isSet("tls") != c.isSet("tls-key"))
        {
            *err = "--tls and --tls-key go together";
            return false;
        }

        o->bindAddress = c.value("bind");
        o->port = std::uint16_t(n);
        o->dataFile = c.value("data");

        if (c.isSet("admin-token-file"))
        {
            const auto token = updraft::base::SecretPrompt::fromFile(c.value("admin-token-file"), err);

            if (!token)
            {
                *err = "--admin-token-file: " + *err;
                return false;
            }

            o->adminToken = *token;
        }

        o->tlsCert = c.value("tls");
        o->tlsKey = c.value("tls-key");

        if (c.isSet("approval-key") != c.isSet("trust") || c.isSet("trust") != c.isSet("root"))
        {
            *err = "--approval-key, --trust and --root go together";
            return false;
        }

        if (!c.isSet("approval-key"))
        {
            return true;
        }

        o->trustFile = c.value("trust");
        o->rootKey = updraft::Trust::rootKeyInText(Fs::readFile(c.value("root"), 16 * 1024).value_or(""));

        if (o->rootKey.empty())
        {
            *err = "--root is not a root certificate";
            return false;
        }

        const auto key = updraft::keys::ApprovalKey::load(
            updraft::keys::KeyRef::file(c.value("approval-key"))); // a server's own key: never one saved for a person

        if (!key.ok())
        {
            *err = "--approval-key: not a base64 Ed25519 secret key (see updraftctl cert request)";
            return false;
        }

        o->approvalKey = key.key;
        return true;
    }
};

int main(int argc, char** argv)
{
    updraft::io::Termination::block(); // before the server threads start
    CommandLine c = ActivationServerMain::commandLine();
    ActivationServer::Options o;
    std::string why;

    if (!c.parse(argc, argv, &why))
    {
        std::cerr << "error: " << why << " (see --help)\n";
        return 2;
    }

    if (c.answered())
    {
        return 0;
    }

    if (!ActivationServerMain::options(c, &o, &why))
    {
        std::cerr << "error: " << why << '\n';
        return 2;
    }

    ActivationServer server(o);

    if (!server.start(&why))
    {
        std::cerr << "updraft-activation-server: " << why << '\n';
        return 1;
    }

    std::cout << "listening on " << server.scheme() << "://" << o.bindAddress << ':' << server.port() << std::endl;

    if (o.approvalKey.empty())
    {
        std::cerr
            << "warning: answers are not approved (--approval-key); installers with a root certificate built in will refuse them\n";
    }

    if (o.adminToken.empty())
    {
        std::cerr << "note: the /admin API is off (--admin-token-file)\n";
    }

    updraft::io::Termination::wait();
    return 0;
}
