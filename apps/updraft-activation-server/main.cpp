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
#include "ActivationServerMain.h"

int main(int argc, char** argv)
{
    return ActivationServerMain::main(argc, argv);
}
