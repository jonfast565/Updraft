#include "Libvirt.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace updraft;

base::Process::Outcome Libvirt::answer(std::string out, int code, std::string err)
{
    base::Process::Outcome outcome;
    outcome.started = true;
    outcome.exitCode = code;
    outcome.output = std::move(out);
    outcome.errorOutput = std::move(err);

    return outcome;
}

base::Process::Outcome Libvirt::run(const std::string& program, std::vector<std::string> a)
{
    const bool virsh = program == "/usr/bin/virsh";

    if (virsh)
    {
        REQUIRE((a.size() > 3 && a[0] == "-q" && a[1] == "-c" && a[2] == "qemu:///session"));
        a.erase(a.begin(), a.begin() + 3);
    }

    calls.push_back((virsh ? "" : "qemu-img ") + base::Text::join(a, " "));

    if (!failing.empty() && a[0] == failing)
    {
        return answer({}, 1, "error: it broke\n");
    }

    if (a[0] == "list")
    {
        return answer(others);
    }

    if (a[0] == "domcapabilities")
    {
        return answer("<x/>", kvm ? 0 : 1);
    }

    if (a[0] == "define")
    {
        defined = base::Fs::readFile(a[1], 1 << 20).value_or("");

        // libvirt picks the firmware, and an old one drops a format it does not know
        if (uefi && !base::Text::contains(defined, "<nvram"))
        {
            defined = base::Text::replaceAll(
                defined, "</os>", "<nvram template=\"/fw/VARS.fd\" format=\"raw\">/vars/lab01.fd</nvram></os>");
        }

        if (uefi && old)
        {
            defined = base::Text::replaceAll(defined, "format=\"qcow2\"", "format=\"raw\"");
        }
    }

    if (a[0] == "dumpxml")
    {
        return answer(templates.contains(a.back()) ? templates[a.back()] : defined);
    }

    if (a[0] == "domstate")
    {
        return answer(state + "\n\n");
    }

    if (a[0] == "dominfo")
    {
        return answer("Id:             -\nState:          shut off\nManaged save:   " + saved +
                      "\nSecurity DOI:   0\n");
    }

    if (a[0] == "snapshot-list")
    {
        return answer(snapshots);
    }

    if (a[0] == "info")
    {
        return answer(info);
    }

    if (a[0] == "screenshot")
    {
        REQUIRE(base::Fs::writeFileAtomic(a.back(), image));
    }

    if (!virsh)
    {
        REQUIRE(base::Fs::writeFileAtomic(a[0] == "convert" ? a.back() : a[4], "disk"));
    }

    return answer({});
}
