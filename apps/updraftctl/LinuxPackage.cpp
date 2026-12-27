#include "LinuxPackage.h"

#include "FileEntry.h"
#include "RpmFiles.h"
#include "RpmHeader.h"
#include "Spec.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"
#include "updraft/base/LegacyDigest.h"
#include "updraft/base/Text.h"
#include "updraft/package/TarEntry.h"
#include "updraft/package/TarWriter.h"

#include <algorithm>
#include <array>

namespace updraft::nativepkg
{

using base::Crypto;
using base::LegacyDigest;
using base::Text;

std::string LinuxPackage::padRight(std::string v, std::size_t n, char fill)
{
    v.resize(std::max(v.size(), n), fill);
    return v;
}

std::string LinuxPackage::field(const std::string& v, std::size_t n)
{
    return padRight(v.substr(0, n), n, ' ');
}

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
        {
            // one '-' per UTF-16 unit of a non-ASCII character, as before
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

    const auto byPath = [](const FileEntry& a, const FileEntry& b)
    {
        return a.path < b.path;
    };

    std::ranges::sort(v, byPath);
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
    const auto sink = [&](const char* d, std::int64_t n)
    {
        buf.append(d, std::size_t(n));
        return true;
    };

    pkg::TarWriter w(sink);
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
    // dpkg runs prerm with "remove" for a real removal and "upgrade" while replacing the package: only the first
    // removes the product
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

    std::string controlTar;
    std::string dataTar;

    if (!tarOf(ctl, ".", &controlTar, error) || !tarOf(files, ".", &dataTar, error))
    {
        return {};
    }

    // uncompressed members are valid for dpkg (1.10.24 and later); the .upkg inside is zstd already
    return "!<arch>\n" + arMember("debian-binary", "2.0\n") + arMember("control.tar", controlTar) +
           arMember("data.tar", dataTar);
}

std::uint32_t LinuxPackage::crc32Of(const std::string& d)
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

std::string LinuxPackage::le(std::uint32_t v, int n)
{
    std::string b;

    for (int i = 0; i < n; ++i)
    {
        b += char((v >> (8 * i)) & 0xFF);
    }

    return b;
}

// A valid gzip stream made of stored (uncompressed) deflate blocks: rpm has no "identity" payload, and the .upkg inside
// is compressed already, so there is nothing to gain from deflating it.
std::string LinuxPackage::gzipStored(const std::string& data)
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

std::string LinuxPackage::buildRpm(const Spec& s, std::string*)
{
    const std::string name = debianName(s.product);
    const std::string version = nativeVersion(s.version);
    RpmFiles files;

    std::uint32_t ino = 1;
    for (const FileEntry& f : payloadFiles(s))
    {
        if (!f.dir || f.path == setupDirFor(s.product))
        {
            files.add(f, ino++); // shared parents (/usr/lib …) belong to the system
        }
    }

    files.payload += RpmFiles::cpioEntry(0, 0, "TRAILER!!!", {});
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
    RpmHeader::be32(lead, 0xedabeedb);
    lead += char(3);
    lead += char(0);
    RpmHeader::be16(lead, 0); // binary package
    RpmHeader::be16(lead, s.arch == "aarch64" ? 19 : 1);
    lead += padRight((name + '-' + version + "-1").substr(0, 65), 66, '\0');
    RpmHeader::be16(lead, 1); // linux
    RpmHeader::be16(lead, 5); // header-style signature
    lead += std::string(16, '\0');
    return lead + sigBlob + header + payload;
}

} // namespace updraft::nativepkg

namespace
{

using namespace updraft;

}
