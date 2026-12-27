#include "NativePackaging.h"
#include "PackageScript.h"

#include "updraft/agent/AgentConfig.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/LegacyDigest.h"
#include "updraft/base/Text.h"
#include "updraft/package/Tar.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <iostream>

namespace updraft::nativepkg
{

using base::Crypto;
using base::LegacyDigest;
using base::Text;

namespace
{

void be16(std::string& b, std::uint16_t v)
{
    b += char(v >> 8);
    b += char(v & 0xff);
}

void be32(std::string& b, std::uint32_t v)
{
    be16(b, std::uint16_t(v >> 16));
    be16(b, std::uint16_t(v & 0xffff));
}

std::string padRight(std::string v, std::size_t n, char fill)
{
    v.resize(std::max(v.size(), n), fill);
    return v;
}

std::string field(const std::string& v, std::size_t n)
{
    return padRight(v.substr(0, n), n, ' ');
}

} // namespace

std::vector<std::string> LinuxPackage::silentSetupArguments(const std::vector<std::string>& sets,
                                                            const std::string& sections)
{
    std::vector<std::string> a{ "/S" };

    for (const std::string& s : sets)
    {
        a.push_back("--set");
        a.push_back(Text::shellQuote(s));
    }

    if (!sections.empty())
    {
        a.push_back("--sections");
        a.push_back(Text::shellQuote(sections));
    }

    return a;
}

std::string LinuxPackage::nativeVersion(const std::string& semver)
{
    const std::size_t dash = semver.find('-');

    if (dash == std::string::npos)
    {
        return semver;
    }

    return semver.substr(0, dash) + '~' + Text::replaceAll(semver.substr(dash + 1), "-", ".");
}

std::string LinuxPackage::debianName(const std::string& product)
{
    std::string n;

    for (std::size_t i = 0; i < product.size(); ++i)
    {
        const auto c = static_cast<unsigned char>(product[i]);

        if (c >= 0x80)
        { // one '-' per UTF-16 unit of a non-ASCII character, as before
            if (c >= 0xC0)
            {
                n += c >= 0xF0 ? "--" : "-";
            }

            continue;
        }

        const char l = char(std::tolower(c));
        const bool ok = (l >= 'a' && l <= 'z') || (l >= '0' && l <= '9') || l == '+' || l == '.' || l == '-';
        n += ok ? l : '-';
    }

    if (n.size() < 2)
    {
        n += "-app";
    }

    if (!std::isalnum(static_cast<unsigned char>(n.front())))
    {
        n.insert(n.begin(), 'p');
    }

    return n;
}

std::string LinuxPackage::setupDirFor(const std::string& product)
{
    return "/usr/lib/updraft/setup/" + debianName(product);
}

std::vector<FileEntry> LinuxPackage::payloadFiles(const Spec& s)
{
    const std::string dir = setupDirFor(s.product);
    std::vector<FileEntry> v;

    std::string acc;
    for (const std::string& part : Text::split(dir, '/'))
    {
        if (part.empty())
        {
            continue;
        }

        acc += "/" + part;
        v.push_back(FileEntry
        {
            acc,
            0755,
            {},
            true
        });
    }

    v.push_back(FileEntry
    {
        dir + "/updraft-setup",
        0755,
        s.stub,
        false
    });
    v.push_back(FileEntry
    {
        dir + "/setup.upkg",
        0644,
        s.upkg,
        false
    });

    if (!s.signature.empty())
    {
        v.push_back(FileEntry
        {
            dir + "/setup.upkg.sig",
            0644,
            s.signature,
            false
        });
    }

    if (!s.agentConfig.empty())
    {
        v.push_back(FileEntry
        {
            dir + "/agent.json",
            0600,
            s.agentConfig,
            false
        });
    }

    std::sort(v.begin(), v.end(),
              [](const FileEntry& a, const FileEntry& b)
              {
                  return a.path < b.path;
              });
    return v;
}

// UPDRAFT_PKG_ROOT is a test hook: it prefixes every path so the scripts can run unprivileged against a scratch tree.
std::string LinuxPackage::scriptPreamble(const Spec& s)
{
    return "ROOT=\"${UPDRAFT_PKG_ROOT:-}\"\nD=\"$ROOT" + setupDirFor(s.product) + "\"\nLOG=\"$ROOT/var/log/updraft/" +
           debianName(s.product) + "\"\n";
}

std::string LinuxPackage::postInstallBody(const Spec& s)
{
    std::string b = scriptPreamble(s);
    b += "mkdir -p \"$ROOT/var/log/updraft\"\n";

    if (!s.agentConfig.empty())
    {
        b += "# enroll this machine: an agent config that is already there is never replaced\n"
             "if [ -f \"$D/agent.json\" ] && [ ! -e \"$ROOT/etc/updraft/agent.json\" ]; then\n"
             "  mkdir -p \"$ROOT/etc/updraft\"\n"
             "  cp \"$D/agent.json\" \"$ROOT/etc/updraft/agent.json\"\n"
             "  chmod 600 \"$ROOT/etc/updraft/agent.json\"\n"
             "fi\n";
    }

    b += "\"$D/updraft-setup\" --package \"$D/setup.upkg\" --log \"$LOG-setup.log\" " +
         Text::join(silentSetupArguments(s.sets, s.sections), " ") + "\n";
    return b;
}

std::string LinuxPackage::preRemoveBody(const Spec& s)
{
    if (s.instDir.empty())
    {
        return ":\n";
    }

    return scriptPreamble(s) + "\"$D/updraft-setup\" --uninstall " + Text::shellQuote(s.instDir) +
           " /S --log \"$LOG-uninstall.log\" || echo \"updraft: the product could not be fully removed (see $LOG-uninstall.log)\" >&2\n";
}

// ------------------------------------------------------------------ deb

std::string LinuxPackage::arMember(const std::string& name, const std::string& data)
{
    // names carry no trailing '/', as dpkg-deb writes them
    std::string m = field(name, 16) + field("0", 12) + field("0", 6) + field("0", 6) + field("100644", 8) +
                    field(std::to_string(data.size()), 10) + "`\n";
    m += data;

    if (data.size() % 2)
    {
        m += '\n';
    }

    return m;
}

bool LinuxPackage::tarOf(const std::vector<FileEntry>& files, const std::string& prefix, std::string* tar,
                         std::string* error)
{
    std::string buf;
    pkg::TarWriter w(
        [&](const char* d, std::int64_t n)
        {
            buf.append(d, std::size_t(n));
            return true;
        });
    pkg::TarEntry root;
    root.path = ".";
    root.type = '5';
    root.mode = 0755;

    if (!w.addEntry(root, error))
    {
        return false;
    }

    for (const FileEntry& f : files)
    {
        pkg::TarEntry e;
        e.path = prefix + f.path;
        e.type = f.dir ? '5' : '0';
        e.mode = f.mode;
        e.data = f.data;

        if (!f.dir && f.data.empty())
        {
            e.size = -1;
        }

        if (!w.addEntry(e, error))
        {
            return false;
        }
    }

    if (!w.finish())
    {
        *error = "write failed";
        return false;
    }

    *tar = std::move(buf);
    return true;
}

std::string LinuxPackage::buildDeb(const Spec& s, std::string* error)
{
    const std::vector<FileEntry> files = payloadFiles(s);
    std::int64_t bytes = 0;
    std::string md5s;

    for (const FileEntry& f : files)
    {
        if (!f.dir)
        {
            bytes += std::int64_t(f.data.size());
            md5s += Crypto::toHex(LegacyDigest::md5(f.data)) + "  " + f.path.substr(1) + "\n";
        }
    }

    const std::string control = "Package: " + debianName(s.product) + "\nVersion: " + nativeVersion(s.version) +
                                "\nArchitecture: " + s.arch + "\nMaintainer: " + s.maintainer +
                                "\nInstalled-Size: " + std::to_string((bytes + 1023) / 1024) +
                                "\nSection: misc\nPriority: optional\nDescription: " + s.description + "\n";
    const std::string shebang = "#!/bin/sh\nset -e\n";
    // dpkg runs prerm with "remove" for a real removal and "upgrade" while replacing the package: only the first removes the product
    const std::string postinst = shebang + "case \"$1\" in\nconfigure)\n" + postInstallBody(s) + ";;\nesac\nexit 0\n";
    const std::string prerm = shebang + "case \"$1\" in\nremove)\n" + preRemoveBody(s) + ";;\nesac\nexit 0\n";
    const std::vector<FileEntry> ctl
    {
        {
            "/control",
            0644,
            control,
            false
        },
        {
            "/md5sums",
            0644,
            md5s,
            false
        },
        {
            "/postinst",
            0755,
            postinst,
            false
        },
        {
            "/prerm",
            0755,
            prerm,
            false
        }
    };

    std::string controlTar, dataTar;

    if (!tarOf(ctl, ".", &controlTar, error) || !tarOf(files, ".", &dataTar, error))
    {
        return {};
    }

    // uncompressed members are valid for dpkg (1.10.24 and later); the .upkg inside is zstd already
    return "!<arch>\n" + arMember("debian-binary", "2.0\n") + arMember("control.tar", controlTar) +
           arMember("data.tar", dataTar);
}

// ------------------------------------------------------------------ rpm

namespace
{

enum RpmType
{
    kInt16 = 3,
    kInt32 = 4,
    kString = 6,
    kBin = 7,
    kStringArray = 8,
    kI18n = 9
};

class RpmHeader
{
public:
    void string(int tag, const std::string& v, bool i18n = false) { put(tag, i18n ? kI18n : kString, 1, v + '\0'); }

    void strings(int tag, const std::vector<std::string>& v)
    {
        std::string d;

        for (const std::string& s : v)
        {
            d += s + '\0';
        }

        put(tag, kStringArray, int(v.size()), d);
    }

    void int32(int tag, const std::vector<std::uint32_t>& v)
    {
        std::string d;

        for (const std::uint32_t x : v)
        {
            be32(d, x);
        }

        put(tag, kInt32, int(v.size()), d);
    }

    void int16(int tag, const std::vector<std::uint16_t>& v)
    {
        std::string d;

        for (const std::uint16_t x : v)
        {
            be16(d, x);
        }

        put(tag, kInt16, int(v.size()), d);
    }

    void bin(int tag, const std::string& v) { put(tag, kBin, int(v.size()), v); }

    // regionTag: 62 (signature header) or 63 (main header). The region entry makes rpm treat the header as one signed unit.
    std::string build(int regionTag) const
    {
        std::vector<Entry> sorted = m_entries;
        std::stable_sort(sorted.begin(), sorted.end(),
                         [](const Entry& a, const Entry& b)
                         {
                             return a.tag < b.tag;
                         });
        std::string store, index;

        for (const Entry& e : sorted)
        {
            const std::size_t align = e.type == kInt16 ? 2 : e.type == kInt32 ? 4 : 1;
            while (store.size() % align)
            {
                store += '\0';
            }

            be32(index, std::uint32_t(e.tag));
            be32(index, std::uint32_t(e.type));
            be32(index, std::uint32_t(store.size()));
            be32(index, std::uint32_t(e.count));
            store += e.data;
        }

        const int nindex = int(sorted.size()) + 1; // including the region entry
        std::string region;
        be32(region, std::uint32_t(regionTag));
        be32(region, kBin);
        be32(region, std::uint32_t(-(nindex * 16)));
        be32(region, 16);
        std::string regionIndex;
        be32(regionIndex, std::uint32_t(regionTag));
        be32(regionIndex, kBin);
        be32(regionIndex, std::uint32_t(store.size()));
        be32(regionIndex, 16);
        store += region;
        std::string h("\x8e\xad\xe8\x01", 4);
        h += std::string(4, '\0');
        be32(h, std::uint32_t(nindex));
        be32(h, std::uint32_t(store.size()));
        return h + regionIndex + index + store;
    }

private:
    struct Entry
    {
        int tag, type, count;
        std::string data;
    };

    void put(int tag, int type, int count, const std::string& d) { m_entries.push_back({ tag, type, count, d }); }

    std::vector<Entry> m_entries;
};

std::string hex8(std::uint32_t v)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string s(8, '0');

    for (int i = 7; i >= 0; --i, v >>= 4)
    {
        s[std::size_t(i)] = kHex[v & 15];
    }

    return s;
}

std::string cpioEntry(std::uint32_t ino, std::uint32_t mode, const std::string& name, const std::string& data)
{
    const std::string nm = name + '\0';
    std::string h = "070701" + hex8(ino) + hex8(mode) + hex8(0) + hex8(0) + hex8(1) + hex8(0) +
                    hex8(std::uint32_t(data.size())) + hex8(0) + hex8(0) + hex8(0) + hex8(0) +
                    hex8(std::uint32_t(nm.size())) + hex8(0);
    h += nm;

    while (h.size() % 4)
    {
        h += '\0';
    }

    h += data;

    while (h.size() % 4)
    {
        h += '\0';
    }

    return h;
}

std::uint32_t crc32Of(const std::string& d)
{
    static const auto table = []
    {
        std::array<std::uint32_t, 256> t{};

        for (std::uint32_t i = 0; i < 256; ++i)
        {
            std::uint32_t c = i;

            for (int k = 0; k < 8; ++k)
            {
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            }

            t[i] = c;
        }

        return t;
    }();
    std::uint32_t c = 0xFFFFFFFFu;

    for (const char b : d)
    {
        c = table[(c ^ static_cast<unsigned char>(b)) & 0xFF] ^ (c >> 8);
    }

    return c ^ 0xFFFFFFFFu;
}

std::string le(std::uint32_t v, int n)
{
    std::string b;

    for (int i = 0; i < n; ++i)
    {
        b += char((v >> (8 * i)) & 0xFF);
    }

    return b;
}

// A valid gzip stream made of stored (uncompressed) deflate blocks: rpm has no "identity" payload, and the .upkg inside is
// compressed already, so there is nothing to gain from deflating it.
std::string gzipStored(const std::string& data)
{
    std::string out("\x1f\x8b\x08\x00\x00\x00\x00\x00\x00\x03", 10);

    std::size_t pos = 0;
    do
    {
        const std::size_t n = std::min<std::size_t>(65535, data.size() - pos);
        out += char(pos + n >= data.size() ? 1 : 0);
        out += le(std::uint32_t(n), 2) + le(~std::uint32_t(n) & 0xFFFF, 2);
        out.append(data, pos, n);
        pos += n;
    } while (pos < data.size());

    return out + le(crc32Of(data), 4) + le(std::uint32_t(data.size()), 4);
}

// The per-file tags of the main header and the cpio payload, built together.
struct RpmFiles
{
    std::string payload;
    std::vector<std::string> dirnames, basenames, digests, linktos, langs, users, groups;
    std::vector<std::uint32_t> sizes, mtimes, flags, dirIdx, inodes, devices, verify;
    std::vector<std::uint16_t> modes, rdevs;
    std::int64_t total = 0;

    void add(const FileEntry& f, std::uint32_t ino)
    {
        const std::size_t slash = f.path.rfind('/');
        const std::string dn = f.path.substr(0, slash + 1), bn = f.path.substr(slash + 1);
        auto at = std::find(dirnames.begin(), dirnames.end(), dn);

        if (at == dirnames.end())
        {
            at = dirnames.insert(dirnames.end(), dn);
        }

        dirIdx.push_back(std::uint32_t(at - dirnames.begin()));
        basenames.push_back(bn);
        const std::uint32_t mode = (f.dir ? 040000u : 0100000u) | std::uint32_t(f.mode);
        modes.push_back(std::uint16_t(mode));
        sizes.push_back(f.dir ? 0u : std::uint32_t(f.data.size()));
        digests.push_back(f.dir ? std::string() : Crypto::sha256Hex(f.data));
        linktos.emplace_back();
        langs.emplace_back();
        users.emplace_back("root");
        groups.emplace_back("root");
        mtimes.push_back(0);
        flags.push_back(0);
        inodes.push_back(ino);
        devices.push_back(1);
        verify.push_back(0xffffffffu);
        rdevs.push_back(0);
        total += f.dir ? 0 : std::int64_t(f.data.size());
        payload +=
            cpioEntry(ino, mode, "." + f.path,
                      f.dir ? std::string() : f.data); // every file in the header is in the archive, directories too
    }
};

} // namespace

std::string LinuxPackage::buildRpm(const Spec& s, std::string*)
{
    const std::string name = debianName(s.product), version = nativeVersion(s.version);
    RpmFiles files;

    std::uint32_t ino = 1;
    for (const FileEntry& f : payloadFiles(s))
    {
        if (!f.dir || f.path == setupDirFor(s.product))
        {
            files.add(f, ino++); // shared parents (/usr/lib …) belong to the system
        }
    }

    files.payload += cpioEntry(0, 0, "TRAILER!!!", {});
    const auto uncompressedPayload =
        std::uint32_t(files.payload.size()); // the signature header's payload size is the uncompressed one
    const std::string payload = gzipStored(files.payload);

    const std::string post = "#!/bin/sh\nset -e\n" + postInstallBody(s);
    // $1 is the number of installed versions after this transaction: 0 only when the last one is being removed
    const std::string preun = "#!/bin/sh\nif [ \"$1\" -eq 0 ]; then\n" + preRemoveBody(s) + "fi\nexit 0\n";

    RpmHeader h;
    h.string(1000, name);
    h.string(1001, version);
    h.string(1002, "1");
    h.string(1004, s.description, true);
    h.string(1005, s.description, true);
    h.int32(1006, { 0u });
    h.string(1007, "localhost");
    h.int32(1009, { std::uint32_t(files.total) });
    h.string(1014, "Proprietary");
    h.string(1016, "Applications/System", true);
    h.string(1021, "linux");
    h.string(1022, s.arch);
    h.string(1024, post);
    h.string(1025, preun);
    h.string(1086, "/bin/sh");
    h.string(1087, "/bin/sh");
    h.int32(1028, files.sizes);
    h.int16(1030, files.modes);
    h.int16(1033, files.rdevs);
    h.int32(1034, files.mtimes);
    h.strings(1035, files.digests);
    h.strings(1036, files.linktos);
    h.int32(1037, files.flags);
    h.strings(1039, files.users);
    h.strings(1040, files.groups);
    h.int32(1045, files.verify);
    h.int32(1095, files.devices);
    h.int32(1096, files.inodes);
    h.strings(1097, files.langs);
    h.int32(1116, files.dirIdx);
    h.strings(1117, files.basenames);
    h.strings(1118, files.dirnames);
    h.string(1124, "cpio");
    h.string(1125, "gzip");
    h.string(1126, "9");
    h.int32(5011, { 8u }); // file digests are SHA-256
    // modern rpm refuses a package with no payload digest ("no digest"): SHA-256 of the payload as stored
    h.strings(5092, { Crypto::sha256Hex(payload) });
    h.int32(5093, { 8u });
    h.strings(1047, { name });
    h.int32(1112, { 8u });
    h.strings(1113, { version + "-1" });
    h.strings(1049,
              { "/bin/sh", "rpmlib(CompressedFileNames)", "rpmlib(PayloadFilesHavePrefix)", "rpmlib(FileDigests)" });
    h.int32(1048, { 0u, 0x1000000u | 0xAu, 0x1000000u | 0xAu, 0x1000000u | 0xAu });
    h.strings(1050, { std::string(), "3.0.4-1", "4.0-1", "4.6.0-1" });
    const std::string header = h.build(63);

    RpmHeader sig;
    sig.string(269, Crypto::toHex(LegacyDigest::sha1(header)));
    sig.string(273, Crypto::sha256Hex(header));
    sig.int32(1000, { std::uint32_t(header.size() + payload.size()) });
    sig.bin(1004, LegacyDigest::md5(header + payload));
    sig.int32(1007, { uncompressedPayload });
    std::string sigBlob = sig.build(62);

    while (sigBlob.size() % 8)
    {
        sigBlob += '\0';
    }

    std::string lead;
    be32(lead, 0xedabeedb);
    lead += char(3);
    lead += char(0);
    be16(lead, 0); // binary package
    be16(lead, s.arch == "aarch64" ? 19 : 1);
    lead += padRight((name + '-' + version + "-1").substr(0, 65), 66, '\0');
    be16(lead, 1); // linux
    be16(lead, 5); // header-style signature
    lead += std::string(16, '\0');
    return lead + sigBlob + header + payload;
}

} // namespace updraft::nativepkg

// ------------------------------------------------------------------ commands

namespace
{

using namespace updraft;
using nativepkg::LinuxPackage;
using nativepkg::Spec;

constexpr int kOk = 0, kFail = 1, kUsage = 2;
constexpr std::size_t kMaxInput = std::size_t(4) << 30;

class LinuxPackageCommand
{
public:
    explicit LinuxPackageCommand(bool rpm)
        : m_rpm(rpm),
          m_kind(rpm ? "rpm" : "deb")
    {}

    int run(const std::vector<std::string>& args)
    {
        base::CommandLine p("updraftctl " + m_kind, m_rpm ? "An RPM package around the setup program"
                                                          : "A Debian package around the setup program");
        p.add({ "output", "file", "Output file", "", { "o" } })
            .add({ "stub", "file", "The Linux updraft-setup program for the target architecture (required)", "" })
            .add(
            {
                "arch", "arch",
                m_rpm ? "x86_64 or aarch64 (default: from the package's target)"
                      : "amd64 or arm64 (default: from the package's target)",
                ""
            })
            .add({ "set", "n=v", "Answer for the silent install: NAME=VALUE (repeatable)", "", {}, true })
            .add({ "sections", "ids", "Sections to install (comma list)", "" })
            .add(
            {
                "agent-config", "file",
                "An agent config to put in /etc/updraft/agent.json when there is none (fleet enrolment)", ""
            })
            .add({ "maintainer", "text", "Maintainer line (deb) ", "" })
            .add({ "signature", "file", "Detached package signature (default: PKG.sig when present)", "" })
            .positionals(0, 64, "FILE.upkg");
        std::string why;

        if (!p.parse(args, &why))
        {
            return usage("error: " + why + "\n");
        }

        if (p.helpRequested())
        {
            std::cout << p.helpText();
            return kOk;
        }

        if (p.positional().size() != 1 || !p.isSet("output") || !p.isSet("stub"))
        {
            return usage(
                "usage: updraftctl " + m_kind +
                " FILE.upkg -o OUT --stub updraft-setup [--arch A] [--set N=V]... [--sections a,b] [--agent-config F]\n");
        }

        const std::string pkgPath = p.positional()[0];
        const auto facts = scriptFacts(pkgPath);

        if (!facts)
        {
            return kFail;
        }

        Spec s;

        if (const int code = fill(p, *facts, pkgPath, &s); code != kOk)
        {
            return code;
        }

        const std::string bytes = m_rpm ? LinuxPackage::buildRpm(s, &why) : LinuxPackage::buildDeb(s, &why);

        if (bytes.empty())
        {
            return fail(why);
        }

        std::error_code ec;
        const std::string outPath =
            base::Fs::utf8(std::filesystem::absolute(base::Fs::path(p.value("output")), ec).lexically_normal());

        if (!base::Fs::writeFileAtomic(outPath, bytes, base::Fs::Access::KeepOrShared, &why))
        {
            return fail("cannot write " + outPath);
        }

        std::cout << "wrote " << outPath << " (" << LinuxPackage::debianName(s.product) << " "
                  << LinuxPackage::nativeVersion(s.version) << ", " << s.arch << ")\n";
        return kOk;
    }

private:
    static int fail(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return kFail;
    }

    static int usage(const std::string& text)
    {
        std::cerr << text;
        return kUsage;
    }

    static bool elfMatches(const std::string& b, const std::string& arch)
    {
        if (b.size() < 20 ||
            b.compare(0, 4,
                      "\x7f"
                      "ELF") != 0 ||
            b[5] != 1)
        {
            return false;
        }

        const auto machine = std::uint16_t(static_cast<unsigned char>(b[18]) | static_cast<unsigned char>(b[19]) << 8);
        return (arch == "amd64" || arch == "x86_64") ? machine == 0x3E : machine == 0xB7;
    }

    std::optional<PackageScript> scriptFacts(const std::string& pkgPath) const
    {
        const base::ScratchDir work;
        std::string why;

        if (!work.isValid())
        {
            fail("cannot make a scratch folder");
            return std::nullopt;
        }

        auto script = PackageScript::read(pkgPath, work.path() + "/pkg", &why);

        if (!script)
        {
            fail(why);
        }

        return script;
    }

    // Checks the script, the architecture and the inputs, and reads them into the spec.
    int fill(const base::CommandLine& p, const PackageScript& f, const std::string& pkgPath, Spec* s) const
    {
        if (f.target.rfind("linux-", 0) != 0)
        {
            return fail("the package is for " + f.target + "; a " + m_kind +
                        " needs a linux package (updraftctl package -p linux-x64 …)");
        }

        if (!f.admin)
        {
            return fail(
                "this script installs for the current user (RequestExecutionLevel user), but a " + m_kind +
                " installs as root, so it would put the product in root's home folder. Use `RequestExecutionLevel admin` "
                "(with InstallDir \"$APPDIR/...\" the product lands in /opt).");
        }

        const bool arm = f.target == "linux-arm64";
        s->arch = p.isSet("arch") ? p.value("arch") : m_rpm ? (arm ? "aarch64" : "x86_64") : (arm ? "arm64" : "amd64");

        const std::vector<std::string> ok =
            m_rpm ? std::vector<std::string>{ "x86_64", "aarch64" } : std::vector<std::string>{ "amd64", "arm64" };
        if (std::find(ok.begin(), ok.end(), s->arch) == ok.end())
        {
            return usage("error: --arch must be " + base::Text::join(ok, " or ") + "\n");
        }

        if (arm != (s->arch == "arm64" || s->arch == "aarch64"))
        {
            return usage("error: --arch " + s->arch + " does not match the package's target " + f.target + "\n");
        }

        if (const int code = readInputs(p, pkgPath, s); code != kOk)
        {
            return code;
        }

        for (const std::string& kv : p.values("set"))
        {
            if (kv.find('=') == std::string::npos || kv.front() == '=')
            {
                return usage("error: --set needs NAME=VALUE (got '" + kv + "')\n");
            }
        }

        s->sets = p.values("set");
        s->sections = p.value("sections");
        s->product = f.product;
        s->name = f.name.empty() ? f.product : f.name;
        s->version = f.version;
        s->description = s->name;
        s->maintainer = p.isSet("maintainer") ? p.value("maintainer") : "Unknown <root@localhost>";
        // where the setup (running as root) will install: needed to remove it again
        std::string why;
        s->instDir = f.linuxRootInstallDir(&why);

        if (s->instDir.empty())
        {
            std::cerr << "warning: cannot work out the install folder (" << why
                      << "); removing the package will not uninstall the product\n";
        }

        return kOk;
    }

    static int readInputs(const base::CommandLine& p, const std::string& pkgPath, Spec* s)
    {
        const auto read = [](const std::string& path, std::string* d)
        {
            auto b = base::Fs::readFile(path, kMaxInput);

            if (!b)
            {
                return false;
            }

            *d = std::move(*b);
            return true;
        };

        if (!read(p.value("stub"), &s->stub))
        {
            return fail("cannot read " + p.value("stub"));
        }

        if (!elfMatches(s->stub, s->arch))
        {
            return fail(p.value("stub") + " is not a little-endian Linux (ELF) program for " + s->arch);
        }

        if (!read(pkgPath, &s->upkg))
        {
            return fail("cannot read " + pkgPath);
        }

        const std::string sigPath = p.isSet("signature") ? p.value("signature") : pkgPath + ".sig";
        std::error_code ec;
        if (std::filesystem::exists(base::Fs::path(sigPath), ec) && !read(sigPath, &s->signature))
        {
            return fail("cannot read " + sigPath);
        }

        if (!p.isSet("agent-config"))
        {
            return kOk;
        }

        if (!read(p.value("agent-config"), &s->agentConfig))
        {
            return fail("cannot read " + p.value("agent-config"));
        }

        std::string why;
        if (!agent::AgentConfig::fromJson(s->agentConfig, &why))
        {
            return fail(p.value("agent-config") + " would be refused by the agent: " + why);
        }

        return kOk;
    }

    bool m_rpm;
    std::string m_kind;
};

} // namespace

int cmdDeb(const std::vector<std::string>& args)
{
    return LinuxPackageCommand(false).run(args);
}

int cmdRpm(const std::vector<std::string>& args)
{
    return LinuxPackageCommand(true).run(args);
}
