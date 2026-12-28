#include "Computer.h"

#include "Rig.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/boot_helper/BootHelper.h"

#include <string>
#include <vector>

using namespace updraft;

Computer::Computer()
{
    s.places.folder = dir.filePath("folder");
    s.places.work = dir.filePath("work");
    s.places.serviceFile = dir.filePath("service.plist");
    s.places.logFile = dir.filePath("log");

    s.places.safe = [this](const std::string& p)
    {
        return !open.contains(p);
    };

    boot_net::DnsmasqProgram::Places places;
    places.system = { dir.filePath("none") };
    places.folder = dir.filePath("copy");
    places.others = { dir.filePath("brew") };
    places.safe = s.places.safe;

    open.insert(dir.filePath("brew"));
    s.programs = boot_net::DnsmasqProgram(places);
    s.self = dir.filePath("self");

    s.run = [this](const std::vector<std::string>& c)
    {
        ran.push_back(base::Text::join(c, " "));
        return starts || ran.back().find("bootstrap") == std::string::npos;
    };

    s.uidOf = [](const std::string& u)
    {
        return u == "jon"    ? std::optional<std::int64_t>(test::kUser)
               : u == "root" ? std::optional<std::int64_t>(0)
                             : std::nullopt;
    };

    s.readAs = [this](std::int64_t uid, const std::string& p, std::string* why)
    {
        readers.insert(uid);
        return base::Fs::readRegular(p, 1000, why);
    };

    s.ask = [this](const std::string&)
    {
        return yes;
    };

    s.say = [this](const std::string& l)
    {
        said.push_back(l);
    };

    s.carries = [](const std::string&, const std::string& a)
    {
        return a == "10.0.0.20";
    };

    test::write(s.self, program({ "/usr/lib/libSystem.B.dylib" }), 0755);
    test::write(dir.filePath("brew"), program({ "/usr/lib/libSystem.B.dylib" }), 0755);
    test::write(dir.filePath("ipxe.efi"), "loader");
    r.network = *base::Json::parse(R"({"interface":"en0","address":"10.0.0.20","dhcp":"proxy"})");
    r.user = "jon";
    r.iPxeEfi = dir.filePath("ipxe.efi");
}
