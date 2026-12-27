#include "FakeBrew.h"

#include "updraft/agent/Catalogue.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent/PortalEndpoint.h"

FakeBrew::FakeBrew()
{
    const std::string d = dirs().front();
    tool("brew", "echo \"$@\" >> " + d +
                     "/log\n"
                     "for a; do name=$a; done\n"
                     "case $1 in\n"
                     "list) [ -f " +
                     d + "/state.$name ] && echo \"$name $(cat " + d +
                     "/state.$name)\" || exit 1;;\n"
                     "install) [ -f " +
                     d + "/broken ] && exit 1; echo 1.0 > " + d +
                     "/state.$name;;\n"
                     "uninstall) rm -f " +
                     d +
                     "/state.$name;;\n"
                     "esac\n");
}
