#include "Linux.h"

#include "updraft/base/Text.h"
#include "updraft/machine_care/LinuxAccounts.h"

#include <doctest/doctest.h>

#include <cmath>
#ifndef _WIN32
#include <sys/stat.h>
#endif

using namespace updraft;
using namespace updraft::agent;

Linux::Linux()
{
    put("/etc/passwd",
        "root:x:0:0:root:/root:/bin/bash\ndaemon:x:1:1::/:/usr/sbin/nologin\nanna:x:1000:1000:Anna:/home/anna:/bin/bash\nbob:x:1001:1001::/home/bob:/bin/bash\n"
        "keys:x:1002:1002::/home/keys:/bin/sh\nnobody:x:65534:65534::/:/usr/sbin/nologin\n");
    put("/etc/shadow",
        "root:!:19000:0:99999:7:::\nanna:$y$a:19000:0:99999:7:::\nbob:$y$b:19000:0:99999:7:::\nkeys:!:19000:0:99999:7:::\n");
    put("/etc/group", "root:x:0:\nsudo:x:27:anna\nusers:x:100:anna,bob\nanna:x:1000:\nbob:x:1001:\nkeys:x:1002:\n");
    put("/etc/sudoers",
        "Defaults env_reset\nroot ALL=(ALL:ALL) ALL\n%sudo   ALL=(ALL:ALL) ALL\n@includedir /etc/sudoers.d\n");
}

Linux::Outcome Linux::run(const std::string& tool, const std::vector<std::string>& args)
{
    ran.push_back(tool.substr(tool.rfind('/') + 1) + " " + base::Text::join(args, " "));

    if (broken)
    {
        return printed("");
    }

    const std::string& who = args.back();

    if (args[0] == "-L")
    {
        swap("/etc/shadow",
             who + ":$y$" + who[0] + ":19000:0:99999:7:::", who + ":!$y$" + who[0] + ":19000:0:99999:7::1:");
    }

    if (args[0] == "-e" && base::Text::contains(text("/etc/shadow"), who + ":!$"))
    {
        swap("/etc/shadow", ":7::1:", ":7:::");
    }

    if (args[0] == "-U")
    {
        swap("/etc/shadow", who + ":!", who + ":");
    }

    if (args[0] == "-a")
    {
        swap("/etc/group", "sudo:x:27:anna", "sudo:x:27:anna," + who);
    }

    if (args[0] == "-d")
    {
        std::string who2 = args[1];
        const bool two = base::Text::contains(text("/etc/group"), "sudo:x:27:anna,bob");

        REQUIRE(two);
        swap("/etc/group", "sudo:x:27:anna,bob", who2 == "anna" ? "sudo:x:27:bob" : "sudo:x:27:anna");
    }

    return printed("");
}

LinuxAccounts Linux::system(unsigned own)
{
    return
    {
        dir.path(),
        [this](const std::string& t, const std::vector<std::string>& a)
        {
            return run(t, a);
        },
        own
    };
}
