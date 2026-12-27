// updraft-boot-helper: root's part of a boot server whose agent runs as a user (docs/netboot.md).
//   sudo updraft-boot-helper install --interface en0 --address 10.0.0.20 --dhcp proxy --efi ipxe.efi
//   updraft-boot-helper status        sudo updraft-boot-helper uninstall
//   updraft-boot-helper run           what the service starts
#include "Program.h"

int main(int argc, char** argv)
{
    return Program::main(argc, argv);
}
