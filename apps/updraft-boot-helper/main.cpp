// updraft-boot-helper: root's part of a boot server whose agent runs as a user (docs/netboot.md).
//   sudo updraft-boot-helper install --interface en0 --address 10.0.0.20 --dhcp proxy --efi ipxe.efi
//   updraft-boot-helper status        sudo updraft-boot-helper uninstall
//   updraft-boot-helper run           what the service starts
#include "Program.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Process.h"
#include "updraft/base/ServiceLog.h"
#include "updraft/base/Text.h"
#include "updraft/boot_helper/BootHelper.h"
#include "updraft/boot_helper/HelperSetup.h"
#include "updraft/io/EventLoop.h"

#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace updraft;

int main(int argc, char** argv)
{
    return Program::main(argc, argv);
}
