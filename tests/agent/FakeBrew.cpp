#include "FakeBrew.h"

#include "updraft/agent/Catalogue.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent/PortalEndpoint.h"

FakeBrew::FakeBrew()
{
    const std::string text = dirs().front();

    tool("brew", "echo \"$@\" >> " + text +
                     "/log\n"
                     "for a; do name=$a; done\n"
                     "case $1 in\n"
                     "list) [ -f " +
                     text + "/state.$name ] && echo \"$name $(cat " + text +
                     "/state.$name)\" || exit 1;;\n"
                     "install) [ -f " +
                     text + "/broken ] && exit 1; echo 1.0 > " + text +
                     "/state.$name;;\n"
                     "uninstall) rm -f " +
                     text +
                     "/state.$name;;\n"
                     "esac\n");
}
