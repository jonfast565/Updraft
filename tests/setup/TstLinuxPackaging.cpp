// .deb and .rpm written by updraftctl: our own readers check the container formats (structure, digests, payload), and
// /bin/sh runs the maintainer scripts against a scratch root so removal vs upgrade is proven, not assumed.
#include "../../apps/updraftctl/LinuxPackage.h"
#include "../../apps/updraftctl/Spec.h"
#include "ArMember.h"
#include "Ent.h"
#include "Hdr.h"
#include "support/Dir.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/ListOps.h"
#include "support/Process.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestFleet.h"
#include "support/TextOps.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/LegacyDigest.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/installers/DebWriter.h"
#include "updraft/installers/LinuxNames.h"
#include "updraft/installers/RpmWriter.h"

#include <cstdint>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using namespace updraft::nativepkg;

namespace
{

std::string buildDeb(const Spec& s, std::string* why)
{
    const ::updraft::test::TempDir work;
    const std::string file = work.path() + "/made.deb";
    *why = updraft::installers::DebWriter::write(LinuxPackage::contents(s), file);

    return why->empty() ? updraft::base::Fs::readFile(file, 1 << 24).value_or("") : std::string();
}

std::string buildRpm(const Spec& s, std::string* why)
{
    const ::updraft::test::TempDir work;
    const std::string file = work.path() + "/made.rpm";
    *why = updraft::installers::RpmWriter::write(LinuxPackage::contents(s), file);

    return why->empty() ? updraft::base::Fs::readFile(file, 1 << 24).value_or("") : std::string();
}

std::string nativeVersion(const char* v)
{
    return updraft::installers::LinuxNames::version(v);
}

std::string debianName(const char* v)
{
    return updraft::installers::LinuxNames::package(v);
}

std::string setupDirFor(const char* v)
{
    return LinuxPackage::setupDirFor(v);
}

std::string bytes(const std::string& s)
{
    return s;
}

std::string elf(std::uint16_t machine)
{
    std::string text(64, '\0');

    text.replace(0, 4,
                 "\x7f"
                 "ELF");
    text[4] = 2;
    text[5] = 1;
    text[18] = char(machine & 0xff);
    text[19] = char(machine >> 8);
    return text + "fake";
}

Spec sample()
{
    Spec spec;
    spec.product = "Acme_Tool";
    spec.name = "Acme Tool";
    spec.version = "1.2.0-beta.1";
    spec.description = "Acme Tool";
    spec.maintainer = "Ops <ops@example.com>";
    spec.arch = "amd64";
    spec.stub = elf(0x3E);
    spec.upkg = ::updraft::test::TextOps::repeated(std::string("not really a package, but bytes\n"), 40);
    spec.sets = { "EDITION=pro", "NAME=O'Brien" };
    spec.sections = "MAIN,DOCS";
    spec.instDir = "/opt/acme-tool";

    return spec;
}

bool writeFile(const std::string& path, const std::string& d, bool exec = false)
{
    ::updraft::test::Dir().mkpath(::updraft::test::FileInfo(path).absolutePath());

    ::updraft::test::File f(path);

    if (!f.open(::updraft::test::File::WriteOnly) || f.write(d) != std::ssize(d))
    {
        return false;
    }

    if (exec)
    {
        f.setPermissions(f.permissions() | ::updraft::test::File::ExeOwner);
    }

    return true;
}

// a stand-in for updraft-setup that records how it was called
const std::string kAgentJson2 = R"({"report":{"url":"https://fleet.example/v1/report"}})";

const std::string kFakeSetup = "#!/bin/sh\necho \"$@\" >> \"$UPDRAFT_PKG_ROOT/calls.log\"\n";

int runSh(const std::string& script, const std::vector<std::string>& args, const std::string& root,
          std::string* output = nullptr)
{
    ::updraft::test::Process p;
    ::updraft::base::Environment env = ::updraft::base::Environment::system();

    env.insert("UPDRAFT_PKG_ROOT", root);
    p.setProcessEnvironment(env);
    p.setProcessChannelMode(::updraft::test::Process::MergedChannels);
    p.start("/bin/sh", ::updraft::test::ListOps::concat(std::vector<std::string>{ script }, args));
    p.waitForFinished(20000);

    if (output)
    {
        *output = p.readAll();
    }

    return p.exitStatus() == ::updraft::test::Process::NormalExit ? p.exitCode() : -1;
}

bool readAr(const std::string& b, std::vector<ArMember>* out, std::string* why)
{
    if (!b.starts_with("!<arch>\n"))
    {
        *why = "no ar magic";

        return false;
    }

    int pos = 8;
    while (pos < std::ssize(b))
    {
        if (pos + 60 > std::ssize(b) || ::updraft::test::TextOps::mid(b, pos + 58, 2) != "`\n")
        {
            *why = "bad member header at " + std::to_string(pos);

            return false;
        }

        const std::string name = ::updraft::base::Text::trimmed(std::string(::updraft::test::TextOps::mid(b, pos, 16)));
        bool ok = false;
        const int size = ::updraft::test::TextOps::toInt(
            ::updraft::base::Text::trimmed(::updraft::test::TextOps::mid(b, pos + 48, 10)), &ok);

        if (!ok || pos + 60 + size > std::ssize(b))
        {
            *why = "bad size";

            return false;
        }

        (*out).push_back({ name, ::updraft::test::TextOps::mid(b, pos + 60, size) });
        pos += 60 + size + (size % 2);
    }

    return true;
}

// ustar: name -> data; directories are listed with a trailing '/'
bool readTar(const std::string& t, std::map<std::string, std::string>* files, std::map<std::string, int>* modes)
{
    int pos = 0;
    while (pos + 512 <= std::ssize(t))
    {
        const std::string part = ::updraft::test::TextOps::mid(t, pos, 512);

        if (::updraft::test::TextOps::count(part, '\0') == 512)
        {
            return true;
        }

        std::string name = ::updraft::test::TextOps::section(std::string(part.substr(0, 100)), 0, 0, 0);

        const std::string prefix =
            ::updraft::test::TextOps::section(std::string(::updraft::test::TextOps::mid(part, 345, 155)), 0, 0, 0);
        if (!prefix.empty())
        {
            name = prefix + '/' + name;
        }

        const int size = ::updraft::test::TextOps::toInt(
            ::updraft::base::Text::trimmed(::updraft::test::TextOps::mid(part, 124, 12)), nullptr, 8);

        (*files)[name] = ::updraft::test::TextOps::mid(t, pos + 512, size);

        if (modes)
        {
            (*modes)[name] = ::updraft::test::TextOps::toInt(
                ::updraft::base::Text::trimmed(::updraft::test::TextOps::mid(part, 100, 8)), nullptr, 8);
        }

        pos += 512 + (size + 511) / 512 * 512;
    }

    return false;
}

std::uint32_t u32(const std::string& b, int p)
{
    return (std::uint32_t(std::uint8_t(b[p])) << 24) | (std::uint32_t(std::uint8_t(b[p + 1])) << 16) |
           (std::uint32_t(std::uint8_t(b[p + 2])) << 8) | std::uint32_t(std::uint8_t(b[p + 3]));
}

bool readHdr(const std::string& b, int pos, int region, Hdr* h, std::string* why)
{
    if (::updraft::test::TextOps::mid(b, pos, 8) != std::string("\x8e\xad\xe8\x01\0\0\0\0", 8))
    {
        *why = "bad header magic";

        return false;
    }

    const int n = int(u32(b, pos + 8));
    const int dl = int(u32(b, pos + 12));
    const int idx = pos + 16;
    const int store = idx + n * 16;

    if (store + dl > std::ssize(b))
    {
        *why = "header overruns the file";

        return false;
    }

    for (int i = 0; i < n; ++i)
    {
        const int tag = int(u32(b, idx + i * 16));
        const int type = int(u32(b, idx + i * 16 + 4));
        const int off = int(u32(b, idx + i * 16 + 8));
        const int cnt = int(u32(b, idx + i * 16 + 12));

        if (i == 0)
        {
            // the region entry: its trailer sits at its offset and says how many entries the region covers
            if (tag != region || type != 7 || cnt != 16)
            {
                *why = "no region entry";

                return false;
            }

            if (int(u32(b, store + off)) != region || int(u32(b, store + off + 8)) != -(n * 16))
            {
                *why = "bad region trailer";

                return false;
            }

            continue;
        }

        if (off < 0 || off > dl)
        {
            *why = ::updraft::base::Text::qtArg(std::string("entry %1 offset out of range"), std::to_string(tag));

            return false;
        }

        h->e[tag] = { type, cnt, ::updraft::test::TextOps::mid(b, store + off, dl - off) };
    }

    h->end = store + dl;
    h->raw = ::updraft::test::TextOps::mid(b, pos, h->end - pos);
    return true;
}

std::vector<std::string> strs(const Ent& e)
{
    std::vector<std::string> list;

    int p = 0;
    for (int i = 0; i < e.count; ++i)
    {
        const int z = static_cast<std::int64_t>(e.data.find('\0', p));

        ::updraft::test::ListOps::append(list, { std::string(::updraft::test::TextOps::mid(e.data, p, z - p)) });
        p = z + 1;
    }

    return list;
}

std::vector<std::uint32_t> ints(const Ent& e)
{
    std::vector<std::uint32_t> list;

    for (int i = 0; i < e.count; ++i)
    {
        ::updraft::test::ListOps::append(list, { u32(e.data, i * 4) });
    }

    return list;
}

std::string str(const Ent& e)
{
    return ::updraft::test::ListOps::value(strs(e), 0);
}

}

class TstLinuxPackaging
{
public:
    void namesAndVersionsMapToWhatDpkgAndRpmAccept()
    {
        UPDRAFT_COMPARE(nativeVersion("1.2.0"), std::string("1.2.0"));
        UPDRAFT_COMPARE(nativeVersion("1.2.0-beta.1"), std::string("1.2.0~beta.1")); // sorts before 1.2.0
        UPDRAFT_COMPARE(nativeVersion("2.0.0-rc-2"), std::string("2.0.0~rc.2"));
        UPDRAFT_COMPARE(debianName("Acme_Tool"), std::string("acme-tool"));
        UPDRAFT_COMPARE(debianName("a"), std::string("a-app"));
        UPDRAFT_COMPARE(debianName("Notes+Pro 2"), std::string("notes+pro-2"));
        UPDRAFT_COMPARE(setupDirFor("Acme_Tool"), std::string("/usr/lib/updraft/setup/acme-tool"));

        const std::string joined =
            updraft::base::Text::join(LinuxPackage::silentSetupArguments({ "A=b c", "N=O'Brien" }, "MAIN,DOCS"), " ");

        UPDRAFT_COMPARE(joined, std::string("/S --set 'A=b c' --set 'N=O'\\''Brien' --sections 'MAIN,DOCS'"));
    }

    void debHasTheMembersAndFilesDpkgExpects()
    {
        const Spec spec = sample();
        std::string why;
        const std::string deb = buildDeb(spec, &why);

        REQUIRE_MESSAGE(!deb.empty(), (why).c_str());

        std::vector<ArMember> members;

        REQUIRE_MESSAGE(readAr(deb, &members, &why), (why).c_str());
        UPDRAFT_COMPARE(members.size(), 3);
        UPDRAFT_COMPARE(members[0].name,
                        std::string("debian-binary")); // dpkg wants these first, in this order, with no '/' suffix
        UPDRAFT_COMPARE(members[0].data, std::string("2.0\n"));
        UPDRAFT_COMPARE(members[1].name, std::string("control.tar"));
        UPDRAFT_COMPARE(members[2].name, std::string("data.tar"));

        std::map<std::string, std::string> ctl;
        std::map<std::string, std::string> data;
        std::map<std::string, int> ctlModes;

        REQUIRE(readTar(members[1].data, &ctl, &ctlModes));
        REQUIRE(readTar(members[2].data, &data, nullptr));

        const std::string control = std::string(ctl["./control"]);

        REQUIRE_MESSAGE((::updraft::base::Text::contains(control, "Package: acme-tool\n") &&
                         ::updraft::base::Text::contains(control, "Version: 1.2.0~beta.1\n") &&
                         ::updraft::base::Text::contains(control, "Architecture: amd64\n") &&
                         ::updraft::base::Text::contains(control, "Maintainer: Ops <ops@example.com>\n") &&
                         ::updraft::base::Text::contains(control, "Installed-Size: 2\n")),
                        (control).c_str());
        UPDRAFT_COMPARE(ctlModes["./postinst"], 0755);
        UPDRAFT_COMPARE(ctlModes["./prerm"], 0755);

        const std::string dir = "./usr/lib/updraft/setup/acme-tool/";

        UPDRAFT_COMPARE(data[dir + "setup.upkg"], bytes(spec.upkg));
        UPDRAFT_COMPARE(data[dir + "updraft-setup"], bytes(spec.stub));
        REQUIRE(data.contains("./usr/lib/updraft/setup/"));

        // every file's md5 is listed
        for (const std::string& name : { std::string("setup.upkg"), std::string("updraft-setup") })
        {
            const std::string line =
                std::string(::updraft::base::Crypto::toHex(::updraft::base::LegacyDigest::md5(data[dir + name]))) +
                "  usr/lib/updraft/setup/acme-tool/" + name;

            REQUIRE_MESSAGE(::updraft::base::Text::contains(std::string(ctl["./md5sums"]), line), (line).c_str());
        }

        REQUIRE(!data.contains(dir + "agent.json")); // only with --agent-config
    }

    // the whole point of the hooks: remove uninstalls the product, upgrade must not
    void debScriptsRunSetupOnConfigureAndUninstallOnlyOnRemove()
    {
        const Spec spec = sample();
        std::string why;
        std::vector<ArMember> members;

        REQUIRE(readAr(buildDeb(spec, &why), &members, &why));

        std::map<std::string, std::string> ctl;

        REQUIRE(readTar(members[1].data, &ctl, nullptr));

        ::updraft::test::TempDir root;
        const std::string setupDir = root.path() + "/usr/lib/updraft/setup/acme-tool";

        REQUIRE(writeFile(setupDir + "/updraft-setup", kFakeSetup, true));
        REQUIRE(writeFile(root.path() + "/postinst", ctl["./postinst"]));
        REQUIRE(writeFile(root.path() + "/prerm", ctl["./prerm"]));

        auto calls = [&]
        {
            ::updraft::test::File f(root.path() + "/calls.log");

            return f.open(::updraft::test::File::ReadOnly) ? std::string(f.readAll()) : std::string();
        };

#ifdef _WIN32
        UPDRAFT_SKIP("the maintainer scripts are POSIX sh for Linux; Windows has no sh to run them");
#endif
        UPDRAFT_COMPARE(runSh(root.path() + "/postinst", { "configure" }, root.path()), 0);
        UPDRAFT_COMPARE(
            ::updraft::base::Text::trimmed(calls()),
            ::updraft::test::TextOps::args(
                std::string(
                    "--package %1/setup.upkg --log %2/var/log/updraft/acme-tool-setup.log /S --set EDITION=pro --set NAME=O'Brien --sections MAIN,DOCS"),
                { setupDir, root.path() }));
        REQUIRE(::updraft::test::FileInfo(root.path() + "/var/log/updraft").isDir());
        ::updraft::test::File::remove(root.path() + "/calls.log");

        for (const std::string& verb : { "upgrade", "failed-upgrade", "deconfigure" })
        {
            UPDRAFT_COMPARE(runSh(root.path() + "/prerm", { verb, "1.3.0" }, root.path()), 0);
            REQUIRE_MESSAGE(calls().empty(), (verb + " must not uninstall the product").c_str());
        }

        UPDRAFT_COMPARE(runSh(root.path() + "/prerm", { "remove" }, root.path()), 0);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(calls(), "--uninstall /opt/acme-tool /S"), (calls()).c_str());

        // postinst ignores everything but configure (e.g. abort-upgrade)
        ::updraft::test::File::remove(root.path() + "/calls.log");
        UPDRAFT_COMPARE(runSh(root.path() + "/postinst", { "abort-upgrade" }, root.path()), 0);
        REQUIRE(calls().empty());
    }

    void rpmContainerIsConsistent()
    {
        Spec spec = sample();
        spec.arch = "x86_64";
        spec.agentConfig = kAgentJson2;
        std::string why;
        const std::string rpm = buildRpm(spec, &why);

        REQUIRE_MESSAGE(!rpm.empty(), (why).c_str());
        UPDRAFT_COMPARE(u32(rpm, 0), std::uint32_t(0xedabeedb));
        UPDRAFT_COMPARE(::updraft::test::TextOps::mid(rpm, 4, 2), std::string("\x03\x00", 2));
        UPDRAFT_COMPARE(
            ::updraft::test::TextOps::section(std::string(::updraft::test::TextOps::mid(rpm, 10, 66)), 0, 0, 0),
            std::string("acme-tool-1.2.0~beta.1-1"));

        Hdr sig;
        Hdr main;

        REQUIRE_MESSAGE(readHdr(rpm, 96, 62, &sig, &why), (why).c_str());

        const int mainPos = (sig.end + 7) / 8 * 8; // the signature header is padded to 8 bytes

        REQUIRE_MESSAGE(readHdr(rpm, mainPos, 63, &main, &why), (why).c_str());

        std::string payload = ::updraft::test::TextOps::mid(rpm, main.end);

        // the signature header's digests really cover this header and payload
        UPDRAFT_COMPARE(str(sig.e[273]),
                        std::string(::updraft::base::Crypto::toHex(::updraft::base::Crypto::sha256(main.raw))));
        UPDRAFT_COMPARE(str(sig.e[269]),
                        std::string(::updraft::base::Crypto::toHex(::updraft::base::LegacyDigest::sha1(main.raw))));
        UPDRAFT_COMPARE(sig.e[1004].data.substr(0, 16), ::updraft::base::LegacyDigest::md5(main.raw + payload));
        UPDRAFT_COMPARE(int(::updraft::test::ListOps::value(ints(sig.e[1000]), 0)),
                        std::ssize(main.raw) + std::ssize(payload));

        UPDRAFT_COMPARE(str(main.e[1000]), std::string("acme-tool"));
        UPDRAFT_COMPARE(str(main.e[1001]), std::string("1.2.0~beta.1"));
        UPDRAFT_COMPARE(str(main.e[1022]), std::string("x86_64"));
        UPDRAFT_COMPARE(str(main.e[1021]), std::string("linux"));
        UPDRAFT_COMPARE(str(main.e[1124]), std::string("cpio"));
        UPDRAFT_COMPARE(::updraft::test::ListOps::value(ints(main.e[5011]), 0), 8u); // SHA-256 file digests
        UPDRAFT_COMPARE(str(main.e[1125]), std::string("gzip")); // rpm has no "identity" payload: a real rpm refused it
        UPDRAFT_COMPARE(::updraft::test::ListOps::value(strs(main.e[5092]), 0),
                        std::string(::updraft::base::Crypto::toHex(
                            ::updraft::base::Crypto::sha256(payload)))); // the payload digest rpm insists on
        UPDRAFT_COMPARE(::updraft::test::ListOps::value(ints(main.e[5093]), 0), 8u);

        // unwrap the gzip: stored deflate blocks, then crc32 and size
        REQUIRE(payload.starts_with(std::string("\x1f\x8b\x08", 3)));

        std::string raw;

        {
            int q = 10;

            for (bool last = false; !last;)
            {
                last = payload[q] & 1;
                UPDRAFT_COMPARE(int(payload[q] & 6), 0); // stored block

                const int n = std::uint8_t(payload[q + 1]) | (std::uint8_t(payload[q + 2]) << 8);

                raw += ::updraft::test::TextOps::mid(payload, q + 5, n);
                q += 5 + n;
            }

            UPDRAFT_COMPARE(int(std::uint8_t(payload[q + 4])) | (std::uint8_t(payload[q + 5]) << 8) |
                                (std::uint8_t(payload[q + 6]) << 16) | (std::uint8_t(payload[q + 7]) << 24),
                            int(raw.size()));
        }

        UPDRAFT_COMPARE(int(::updraft::test::ListOps::value(ints(sig.e[1007]), 0)),
                        raw.size()); // the uncompressed size
        payload = raw;

        // file list: dirnames + basenames reassemble to the paths, in the order of the payload
        const std::vector<std::string> dirs = strs(main.e[1118]);
        const std::vector<std::string> bases = strs(main.e[1117]);
        const std::vector<std::string> digests = strs(main.e[1035]);
        const std::vector<std::uint32_t> dirIdx = ints(main.e[1116]);
        const std::vector<std::uint32_t> sizes = ints(main.e[1028]);
        std::vector<std::string> paths;

        for (int i = 0; i < std::ssize(bases); ++i)
        {
            ::updraft::test::ListOps::append(paths, { dirs[int(dirIdx[i])] + bases[i] });
        }

        const std::string base = "/usr/lib/updraft/setup/acme-tool";

        UPDRAFT_COMPARE(paths, (std::vector<std::string>
        {
            base, base + "/agent.json", base + "/setup.upkg", base + "/updraft-setup"
        }));

        int pos = 0;
        int i = 0;
        std::map<std::string, std::string> contents;

        for (;; ++i)
        {
            REQUIRE_MESSAGE(::updraft::test::TextOps::mid(payload, pos, 6) == "070701", "cpio newc magic");

            const std::uint32_t size = ::updraft::test::TextOps::toUInt(
                ::updraft::test::TextOps::mid(payload, pos + 6 + 6 * 8, 8), nullptr, 16);
            const std::uint32_t nameSize = ::updraft::test::TextOps::toUInt(
                ::updraft::test::TextOps::mid(payload, pos + 6 + 11 * 8, 8), nullptr, 16);
            const std::string name = std::string(::updraft::test::TextOps::mid(payload, pos + 110, int(nameSize) - 1));
            int p = pos + 110 + int(nameSize);
            p = (p + 3) / 4 * 4;

            if (name == "TRAILER!!!")
            {
                break;
            }

            REQUIRE(i < paths.size());
            UPDRAFT_COMPARE(name, "." + paths[i]);
            contents[paths[i]] = ::updraft::test::TextOps::mid(payload, p, int(size));
            UPDRAFT_COMPARE(int(size), int(sizes[i]));

            if (!digests[i].empty())
            {
                UPDRAFT_COMPARE(digests[i], std::string(::updraft::base::Crypto::toHex(
                                                ::updraft::base::Crypto::sha256(contents[paths[i]]))));
            }

            pos = (p + int(size) + 3) / 4 * 4;
        }

        UPDRAFT_COMPARE(i, int(paths.size()));
        UPDRAFT_COMPARE(contents[base + "/setup.upkg"], bytes(spec.upkg));
    }

    void rpmModesAndRequiresFollowTheFormat()
    {
        Spec spec = sample();
        spec.arch = "x86_64";
        std::string why;
        const std::string rpm = buildRpm(spec, &why);
        Hdr sig;
        Hdr main;

        REQUIRE(readHdr(rpm, 96, 62, &sig, &why));
        REQUIRE_MESSAGE(readHdr(rpm, (sig.end + 7) / 8 * 8, 63, &main, &why), (why).c_str());

        const Ent& modes = main.e[1030];

        UPDRAFT_COMPARE(modes.type, 3);

        const auto mode = [&](int i)
        {
            return (std::uint16_t(std::uint8_t(modes.data[i * 2])) << 8) |
                   std::uint16_t(std::uint8_t(modes.data[i * 2 + 1]));
        };

        UPDRAFT_COMPARE(int(mode(0)), 040755);  // the product's own folder
        UPDRAFT_COMPARE(int(mode(1)), 0100644); // setup.upkg
        UPDRAFT_COMPARE(int(mode(2)), 0100755); // updraft-setup

        const std::vector<std::string> req = strs(main.e[1049]);

        REQUIRE(((std::ranges::find(req, "rpmlib(PayloadFilesHavePrefix)") != req.end()) &&
                 (std::ranges::find(req, "rpmlib(FileDigests)") != req.end()) &&
                 (std::ranges::find(req, "/bin/sh") != req.end())));
        UPDRAFT_COMPARE(str(main.e[1086]), std::string("/bin/sh"));
    }

    // %preun gets the number of versions left: only 0 (a real erase) may uninstall; 1 is an upgrade
    void rpmScriptsUninstallOnlyOnRealErase()
    {
        Spec spec = sample();
        spec.arch = "x86_64";
        spec.agentConfig = "{\"a\":1}";
        std::string why;
        const std::string rpm = buildRpm(spec, &why);
        Hdr sig;
        Hdr main;

        REQUIRE(readHdr(rpm, 96, 62, &sig, &why));
        REQUIRE(readHdr(rpm, (sig.end + 7) / 8 * 8, 63, &main, &why));

        ::updraft::test::TempDir root;
        const std::string setupDir = root.path() + "/usr/lib/updraft/setup/acme-tool";

        REQUIRE(writeFile(setupDir + "/updraft-setup", kFakeSetup, true));
        REQUIRE(writeFile(setupDir + "/agent.json", "{\"a\":1}"));
        REQUIRE(writeFile(root.path() + "/post", str(main.e[1024])));
        REQUIRE(writeFile(root.path() + "/preun", str(main.e[1025])));

        auto calls = [&]
        {
            ::updraft::test::File f(root.path() + "/calls.log");

            return f.open(::updraft::test::File::ReadOnly) ? std::string(f.readAll()) : std::string();
        };

        // %post: install ($1 = 1) and upgrade ($1 = 2) both (re)run the setup, and the agent config is placed once
#ifdef _WIN32
        UPDRAFT_SKIP("the maintainer scripts are POSIX sh for Linux; Windows has no sh to run them");
#endif
        UPDRAFT_COMPARE(runSh(root.path() + "/post", { "1" }, root.path()), 0);
        REQUIRE(::updraft::base::Text::contains(calls(), "/S --set EDITION=pro"));
        UPDRAFT_COMPARE(::updraft::test::File(root.path() + "/etc/updraft/agent.json").size(), std::int64_t(7));
        REQUIRE(writeFile(root.path() + "/etc/updraft/agent.json", "{\"mine\":true}")); // an admin's own config
        UPDRAFT_COMPARE(runSh(root.path() + "/post", { "2" }, root.path()), 0);

        ::updraft::test::File f(root.path() + "/etc/updraft/agent.json");

        REQUIRE(f.open(::updraft::test::File::ReadOnly));
        UPDRAFT_COMPARE(f.readAll(), std::string("{\"mine\":true}"));
        ::updraft::test::File::remove(root.path() + "/calls.log");

        UPDRAFT_COMPARE(runSh(root.path() + "/preun", { "1" }, root.path()), 0);
        REQUIRE_MESSAGE(calls().empty(), "an upgrade must not uninstall the product");
        UPDRAFT_COMPARE(runSh(root.path() + "/preun", { "0" }, root.path()), 0);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(calls(), "--uninstall /opt/acme-tool /S"), (calls()).c_str());
    }

    // the command: it works out the install folder from the script and refuses what cannot work on the target
    void commandChecksStubArchitectureAndPackageTarget()
    {
        ::updraft::test::TempDir d;

        REQUIRE(writeFile(d.path() + "/payload/a.txt", "hi"));
        REQUIRE(writeFile(
            d.path() + "/t.uds",
            "Product \"acme-tool\"\nName \"Acme Tool\"\nVersion 1.2.0-beta.1\nRequestExecutionLevel admin\n"
            "InstallDir \"$APPDIR/acme-tool\"\nSection \"m\" MAIN /required\n  File \"a.txt\"\nSectionEnd\n"));

        auto ctl = [&](const std::vector<std::string>& a, std::string* text)
        {
            ::updraft::test::Process p;

            p.setProcessChannelMode(::updraft::test::Process::MergedChannels);
            p.start(UPDRAFTCTL_EXE, a);
            p.waitForFinished(30000);

            *text = std::string(p.readAll());

            return p.exitCode();
        };

        std::string text;

        UPDRAFT_COMPARE(ctl(
        {
            "package", d.path() + "/t.uds", "--payload", d.path() + "/payload", "-p", "linux-x64", "-o",
            d.path() + "/lin.upkg"
        },
                            &text),
                        0);
        UPDRAFT_COMPARE(ctl(
        {
            "package", d.path() + "/t.uds", "--payload", d.path() + "/payload", "-p", "linux-arm64", "-o",
            d.path() + "/arm.upkg"
        },
                            &text),
                        0);
        UPDRAFT_COMPARE(ctl(
        {
            "package", d.path() + "/t.uds", "--payload", d.path() + "/payload", "-p", "macos-arm64", "-o",
            d.path() + "/mac.upkg"
        },
                            &text),
                        0);
        REQUIRE(writeFile(d.path() + "/setup-x64", elf(0x3E)));
        REQUIRE(writeFile(d.path() + "/setup-arm", elf(0xB7)));
        REQUIRE(writeFile(d.path() + "/setup-mac", std::string("\xcf\xfa\xed\xfe") + std::string(80, '\0')));
        REQUIRE(writeFile(d.path() + "/agent.json",
                          R"({"policy_repo":"acme/policy","root_certificate":")" +
                              updraft::base::Crypto::toBase64(updraft::test::TestFleet().root.front().der()) +
                              R"(","products":[],"report":{"url":"https://fleet.example/v1/report"}})"));
        REQUIRE(writeFile(d.path() + "/bad.json", "[1]"));

        // a per-user script cannot be wrapped: the package installs as root and would use root's home folder
        REQUIRE(writeFile(
            d.path() + "/u.uds",
            "Product \"acme-user\"\nName \"Acme User\"\nVersion 1.0.0\nInstallDir \"$APPDIR/acme-user\"\nSection \"m\" MAIN /required\n  File \"a.txt\"\nSectionEnd\n"));
        UPDRAFT_COMPARE(ctl(
        {
            "package", d.path() + "/u.uds", "--payload", d.path() + "/payload", "-p", "linux-x64", "-o",
            d.path() + "/user.upkg"
        },
                            &text),
                        0);

        for (const char* kind : { "deb", "rpm" })
        {
            UPDRAFT_COMPARE(
                ctl({ kind, d.path() + "/user.upkg", "-o", d.path() + "/u.out", "--stub", d.path() + "/setup-x64" },
                    &text),
                1);
            REQUIRE_MESSAGE((::updraft::base::Text::contains(text, "RequestExecutionLevel admin") &&
                             !::updraft::test::FileInfo::exists(d.path() + "/u.out")),
                            (text).c_str());
        }

        UPDRAFT_COMPARE(ctl(
        {
            "deb", d.path() + "/lin.upkg", "-o", d.path() + "/a.deb", "--stub", d.path() + "/setup-x64",
            "--agent-config", d.path() + "/agent.json"
        },
                            &text),
                        0);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(text, "acme-tool 1.2.0~beta.1, amd64"), (text).c_str());

        std::vector<ArMember> members;
        std::string why;
        ::updraft::test::File deb(d.path() + "/a.deb");

        REQUIRE(deb.open(::updraft::test::File::ReadOnly));
        REQUIRE(readAr(deb.readAll(), &members, &why));

        std::map<std::string, std::string> data;
        std::map<std::string, std::string> ctlFiles;

        REQUIRE(readTar(members[2].data, &data, nullptr));
        REQUIRE(readTar(members[1].data, &ctlFiles, nullptr));
        REQUIRE(data.contains("./usr/lib/updraft/setup/acme-tool/agent.json"));
        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(std::string(ctlFiles["./prerm"]), "--uninstall '/opt/acme-tool'"),
            "the install folder comes from the script's $APPDIR");

        UPDRAFT_COMPARE(
            ctl({ "rpm", d.path() + "/arm.upkg", "-o", d.path() + "/a.rpm", "--stub", d.path() + "/setup-arm" }, &text),
            0);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(text, "aarch64"), (text).c_str());

        // wrong stub for the architecture, a macOS program, a package for another OS, mismatched --arch, a bad agent
        // config
        REQUIRE(ctl({ "deb", d.path() + "/lin.upkg", "-o", d.path() + "/b.deb", "--stub", d.path() + "/setup-arm" },
                    &text) != 0);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(text, "not a little-endian Linux"), (text).c_str());
        REQUIRE(ctl({ "deb", d.path() + "/lin.upkg", "-o", d.path() + "/b.deb", "--stub", d.path() + "/setup-mac" },
                    &text) != 0);
        REQUIRE(ctl({ "deb", d.path() + "/mac.upkg", "-o", d.path() + "/b.deb", "--stub", d.path() + "/setup-x64" },
                    &text) != 0);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(text, "needs a linux package"), (text).c_str());
        REQUIRE(ctl(
        {
            "deb", d.path() + "/lin.upkg", "-o", d.path() + "/b.deb", "--stub", d.path() + "/setup-x64", "--arch",
            "arm64"
        },
                    &text) != 0);
        REQUIRE(ctl(
        {
            "deb", d.path() + "/lin.upkg", "-o", d.path() + "/b.deb", "--stub", d.path() + "/setup-x64",
            "--agent-config", d.path() + "/bad.json"
        },
                    &text) != 0);
        REQUIRE(writeFile(d.path() + "/keyless.json",
                          R"({"policy_repo":"acme/policy"})")); // JSON, but no agent starts with it
        REQUIRE(ctl(
        {
            "deb", d.path() + "/lin.upkg", "-o", d.path() + "/b.deb", "--stub", d.path() + "/setup-x64",
            "--agent-config", d.path() + "/keyless.json"
        },
                    &text) != 0);
        REQUIRE(ctl({ "deb", d.path() + "/lin.upkg", "-o", d.path() + "/b.deb" }, &text) != 0); // --stub is required
        REQUIRE(!::updraft::test::FileInfo::exists(d.path() + "/b.deb"));
    }

    void withoutAnInstallFolderNothingIsUninstalled()
    {
        Spec spec = sample();

        spec.instDir.clear();
        UPDRAFT_COMPARE(LinuxPackage::preRemoveBody(spec), std::string(":\n"));
    }
};

UPDRAFT_CASE(TstLinuxPackaging, namesAndVersionsMapToWhatDpkgAndRpmAccept)
UPDRAFT_CASE(TstLinuxPackaging, debHasTheMembersAndFilesDpkgExpects)
UPDRAFT_CASE(TstLinuxPackaging, debScriptsRunSetupOnConfigureAndUninstallOnlyOnRemove)
UPDRAFT_CASE(TstLinuxPackaging, rpmContainerIsConsistent)
UPDRAFT_CASE(TstLinuxPackaging, rpmModesAndRequiresFollowTheFormat)
UPDRAFT_CASE(TstLinuxPackaging, rpmScriptsUninstallOnlyOnRealErase)
UPDRAFT_CASE(TstLinuxPackaging, commandChecksStubArchitectureAndPackageTarget)
UPDRAFT_CASE(TstLinuxPackaging, withoutAnInstallFolderNothingIsUninstalled)
