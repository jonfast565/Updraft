// updraft-activation-server: answers `Activation` requests from installers. See ActivationServer.h for the API. Links
// no Qt.
//
//   updraft-activation-server --port 8443 --data licenses.json --approval-key approval.key --trust trust.json --root
//   root.pem \
//                             --admin-token-file FILE --tls cert.pem --tls-key key.pem
//
// approval.key: updraftctl cert request licences --key-out approval.key --out licences.csr, then on the computer with
// the root: updraftctl cert issue licences.csr --fingerprint ... --service --may activation
//
// The first line on stdout is "listening on <scheme>://<address>:<port>" (tests start it with --port 0 and read it).
// SIGINT or SIGTERM stops it cleanly.
#include "ActivationServer.h"
#include "ActivationServerMain.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/SecretPrompt.h"
#include "updraft/io/Termination.h"
#include "updraft/model/Trust.h"

#include <cstdlib>
#include <iostream>

using updraft::base::CommandLine;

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
