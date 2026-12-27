// updraftd — the Updraft update agent (headless; standard C++, no Qt).
//   updraftd --config FILE [--foreground | --daemonize [--pidfile F]]
//   updraftd install-service|uninstall-service --config FILE [--user|--system]
//   updraftd enrol --config FILE --code CODE [--server URL --root ROOT.pem]
//   updraftd settings-apply --config FILE --changes FILE --sha256 HASH   (the window runs it)
//   updraftd proxmox-setup --bridge NAME ...
//   updraftd protect-dnsmasq [--from FILE] [--yes]
#include "Daemon.h"
#include "ProtectDnsmasqCommand.h"
#include "ProxmoxSetupCommand.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/Enrolment.h"
#include "updraft/agent/OwnFile.h"
#include "updraft/agent/SettingChoices.h"
#include "updraft/agent/StatePrep.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/ServiceLog.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io/Metered.h"
#include "updraft/io/SystemProxy.h"
#include "updraft/io_curl/CurlHttpClient.h"
#if defined(UPDRAFT_WINDOWS_SUPPORT) && defined(_WIN32)
#include "ServiceWin.h"
#endif

#include <csignal>
#if defined(UPDRAFT_WINDOWS_SUPPORT) && defined(_WIN32)
#define UPDRAFTD_SCM 1
#endif
#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

int main(int argc, char** argv)
{
    return Daemon::main(argc, argv);
}
