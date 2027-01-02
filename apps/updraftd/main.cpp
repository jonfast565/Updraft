// updraftd — the Updraft update agent (headless; standard C++, no Qt).
//   updraftd --config FILE [--foreground | --daemonize [--pidfile F]]
//   updraftd install-service|uninstall-service --config FILE [--user|--system]
//   updraftd enroll --config FILE --code CODE [--server URL --root ROOT.pem]
//   updraftd settings-apply --config FILE --changes FILE --sha256 HASH   (the window runs it)
//   updraftd proxmox-setup --bridge NAME ...
//   updraftd github-setup --organization NAME --app ID --key FILE ...
//   updraftd protect-dnsmasq [--from FILE] [--yes]
#include "Daemon.h"

int main(int argc, char** argv)
{
    return Daemon::main(argc, argv);
}
