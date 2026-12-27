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
#include <cctype>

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
    std::vector<std::string> list{ "/S" };

    for (const std::string& s : sets)
    {
        list.push_back("--set");
        list.push_back(Text::shellQuote(s));
    }

    if (!sections.empty())
    {
        list.push_back("--sections");
        list.push_back(Text::shellQuote(sections));
    }

    return list;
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

const char* LinuxPackage::dashesFor(unsigned char byte)
{
    // one '-' per UTF-16 unit of a non-ASCII character, as before
    if (byte < 0xC0)
    {
        return "";
    }

    return byte >= 0xF0 ? "--" : "-";
}

std::string LinuxPackage::debianName(const std::string& product)
{
    std::string text;

    for (std::size_t i = 0; i < product.size(); ++i)
    {
        const auto character = static_cast<unsigned char>(product[i]);

        if (character >= 0x80)
        {
            text += dashesFor(character);
            continue;
        }

        const char lower = char(std::tolower(character));
        const bool isAllowed = (lower >= 'a' && lower <= 'z') || (lower >= '0' && lower <= '9') || lower == '+' ||
                               lower == '.' || lower == '-';
        text += isAllowed ? lower : '-';
    }

    if (text.size() < 2)
    {
        text += "-app";
    }

    if (!std::isalnum(static_cast<unsigned char>(text.front())))
    {
        text.insert(text.begin(), 'p');
    }

    return text;
}

std::string LinuxPackage::setupDirFor(const std::string& product)
{
    return "/usr/lib/updraft/setup/" + debianName(product);
}

std::vector<FileEntry> LinuxPackage::payloadFiles(const Spec& s)
{
    const std::string dir = setupDirFor(s.product);
    std::vector<FileEntry> entries;

    std::string acc;
    for (const std::string& part : Text::split(dir, '/'))
    {
        if (part.empty())
        {
            continue;
        }

        acc += "/" + part;
        entries.push_back(FileEntry
        {
            acc,
            0755,
            {},
            true
        });
    }

    entries.push_back(FileEntry
    {
        dir + "/updraft-setup",
        0755,
        s.stub,
        false
    });
    entries.push_back(FileEntry
    {
        dir + "/setup.upkg",
        0644,
        s.upkg,
        false
    });

    if (!s.signature.empty())
    {
        entries.push_back(FileEntry
        {
            dir + "/setup.upkg.sig",
            0644,
            s.signature,
            false
        });
    }

    if (!s.agentConfig.empty())
    {
        entries.push_back(FileEntry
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

    std::ranges::sort(entries, byPath);
    return entries;
}

// UPDRAFT_PKG_ROOT is a test hook: it prefixes every path so the scripts can run unprivileged against a scratch tree.
std::string LinuxPackage::scriptPreamble(const Spec& s)
{
    return "ROOT=\"${UPDRAFT_PKG_ROOT:-}\"\nD=\"$ROOT" + setupDirFor(s.product) + "\"\nLOG=\"$ROOT/var/log/updraft/" +
           debianName(s.product) + "\"\n";
}

std::string LinuxPackage::postInstallBody(const Spec& s)
{
    std::string text = scriptPreamble(s);
    text += "mkdir -p \"$ROOT/var/log/updraft\"\n";

    if (!s.agentConfig.empty())
    {
        text += "# enroll this machine: an agent config that is already there is never replaced\n"
                "if [ -f \"$D/agent.json\" ] && [ ! -e \"$ROOT/etc/updraft/agent.json\" ]; then\n"
                "  mkdir -p \"$ROOT/etc/updraft\"\n"
                "  cp \"$D/agent.json\" \"$ROOT/etc/updraft/agent.json\"\n"
                "  chmod 600 \"$ROOT/etc/updraft/agent.json\"\n"
                "fi\n";
    }

    text += "\"$D/updraft-setup\" --package \"$D/setup.upkg\" --log \"$LOG-setup.log\" " +
            Text::join(silentSetupArguments(s.sets, s.sections), " ") + "\n";
    return text;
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
    std::string text = field(name, 16) + field("0", 12) + field("0", 6) + field("0", 6) + field("100644", 8) +
                       field(std::to_string(data.size()), 10) + "`\n";
    text += data;

    if (data.size() % 2)
    {
        text += '\n';
    }

    return text;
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

    pkg::TarWriter writer(sink);
    pkg::TarEntry root;
    root.path = ".";
    root.type = '5';
    root.mode = 0755;

    if (!writer.addEntry(root, error))
    {
        return false;
    }

    for (const FileEntry& f : files)
    {
        pkg::TarEntry entry;
        entry.path = prefix + f.path;
        entry.type = f.dir ? '5' : '0';
        entry.mode = f.mode;
        entry.data = f.data;

        if (!f.dir && f.data.empty())
        {
            entry.size = -1;
        }

        if (!writer.addEntry(entry, error))
        {
            return false;
        }
    }

    if (!writer.finish())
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
    std::string text;

    for (int i = 0; i < n; ++i)
    {
        text += char((v >> (8 * i)) & 0xFF);
    }

    return text;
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

void LinuxPackage::addAbout(RpmHeader* header, const Spec& spec, std::uint32_t size)
{
    RpmHeader& rpmHeader = *header;
    const std::string name = debianName(spec.product);
    const std::string version = nativeVersion(spec.version);
    rpmHeader.string(1000, name);
    rpmHeader.string(1001, version);
    rpmHeader.string(1002, "1");
    rpmHeader.string(1004, spec.description, true);
    rpmHeader.string(1005, spec.description, true);
    rpmHeader.int32(1006, { 0u });
    rpmHeader.string(1007, "localhost");
    rpmHeader.int32(1009, { size });
    rpmHeader.string(1014, "Proprietary");
    rpmHeader.string(1016, "Applications/System", true);
    rpmHeader.string(1021, "linux");
    rpmHeader.string(1022, spec.arch);
}

void LinuxPackage::addScripts(RpmHeader* header, const Spec& spec)
{
    RpmHeader& rpmHeader = *header;
    const std::string post = "#!/bin/sh\nset -e\n" + postInstallBody(spec);
    // $1 is the number of installed versions after this transaction: 0 only when the last one is being removed
    const std::string preun = "#!/bin/sh\nif [ \"$1\" -eq 0 ]; then\n" + preRemoveBody(spec) + "fi\nexit 0\n";

    rpmHeader.string(1024, post);
    rpmHeader.string(1025, preun);
    rpmHeader.string(1086, "/bin/sh");
    rpmHeader.string(1087, "/bin/sh");
}

void LinuxPackage::addFiles(RpmHeader* header, const RpmFiles& files)
{
    RpmHeader& rpmHeader = *header;
    rpmHeader.int32(1028, files.sizes);
    rpmHeader.int16(1030, files.modes);
    rpmHeader.int16(1033, files.rdevs);
    rpmHeader.int32(1034, files.mtimes);
    rpmHeader.strings(1035, files.digests);
    rpmHeader.strings(1036, files.linktos);
    rpmHeader.int32(1037, files.flags);
    rpmHeader.strings(1039, files.users);
    rpmHeader.strings(1040, files.groups);
    rpmHeader.int32(1045, files.verify);
    rpmHeader.int32(1095, files.devices);
    rpmHeader.int32(1096, files.inodes);
    rpmHeader.strings(1097, files.langs);
    rpmHeader.int32(1116, files.dirIdx);
    rpmHeader.strings(1117, files.basenames);
    rpmHeader.strings(1118, files.dirnames);
}

void LinuxPackage::addPayload(RpmHeader* header, const std::string& payload)
{
    RpmHeader& rpmHeader = *header;
    rpmHeader.string(1124, "cpio");
    rpmHeader.string(1125, "gzip");
    rpmHeader.string(1126, "9");
    rpmHeader.int32(5011, { 8u }); // file digests are SHA-256
    // modern rpm refuses a package with no payload digest ("no digest"): SHA-256 of the payload as stored
    rpmHeader.strings(5092, { Crypto::sha256Hex(payload) });
    rpmHeader.int32(5093, { 8u });
}

void LinuxPackage::addRelations(RpmHeader* header, const std::string& name, const std::string& version)
{
    RpmHeader& rpmHeader = *header;
    rpmHeader.strings(1047, { name });
    rpmHeader.int32(1112, { 8u });
    rpmHeader.strings(1113, { version + "-1" });
    rpmHeader.strings(
        1049, { "/bin/sh", "rpmlib(CompressedFileNames)", "rpmlib(PayloadFilesHavePrefix)", "rpmlib(FileDigests)" });
    rpmHeader.int32(1048, { 0u, 0x1000000u | 0xAu, 0x1000000u | 0xAu, 0x1000000u | 0xAu });
    rpmHeader.strings(1050, { std::string(), "3.0.4-1", "4.0-1", "4.6.0-1" });
}

std::string LinuxPackage::rpmSignature(const std::string& header, const std::string& payload,
                                       std::uint32_t unpackedSize)
{
    RpmHeader signature;
    signature.string(269, Crypto::toHex(LegacyDigest::sha1(header)));
    signature.string(273, Crypto::sha256Hex(header));
    signature.int32(1000, { std::uint32_t(header.size() + payload.size()) });
    signature.bin(1004, LegacyDigest::md5(header + payload));
    signature.int32(1007, { unpackedSize });
    std::string blob = signature.build(62);

    while (blob.size() % 8)
    {
        blob += '\0';
    }

    return blob;
}

std::string LinuxPackage::rpmLead(const std::string& package, const std::string& arch)
{
    std::string lead;
    RpmHeader::be32(lead, 0xedabeedb);
    lead += char(3);
    lead += char(0);
    RpmHeader::be16(lead, 0); // binary package
    RpmHeader::be16(lead, arch == "aarch64" ? 19 : 1);
    lead += padRight(package.substr(0, 65), 66, '\0');
    RpmHeader::be16(lead, 1); // linux
    RpmHeader::be16(lead, 5); // header-style signature
    lead += std::string(16, '\0');
    return lead;
}

std::string LinuxPackage::buildRpm(const Spec& spec, std::string*)
{
    const std::string name = debianName(spec.product);
    const std::string version = nativeVersion(spec.version);
    RpmFiles files;

    std::uint32_t ino = 1;
    for (const FileEntry& file : payloadFiles(spec))
    {
        if (!file.dir || file.path == setupDirFor(spec.product))
        {
            files.add(file, ino++); // shared parents (/usr/lib …) belong to the system
        }
    }

    files.payload += RpmFiles::cpioEntry(0, 0, "TRAILER!!!", {});
    const auto uncompressedPayload =
        std::uint32_t(files.payload.size()); // the signature header's payload size is the uncompressed one
    const std::string payload = gzipStored(files.payload);

    RpmHeader rpmHeader;
    addAbout(&rpmHeader, spec, std::uint32_t(files.total));
    addScripts(&rpmHeader, spec);
    addFiles(&rpmHeader, files);
    addPayload(&rpmHeader, payload);
    addRelations(&rpmHeader, name, version);
    const std::string header = rpmHeader.build(63);

    return rpmLead(name + '-' + version + "-1", spec.arch) + rpmSignature(header, payload, uncompressedPayload) +
           header + payload;
}

} // namespace updraft::nativepkg

namespace
{

using namespace updraft;

}
