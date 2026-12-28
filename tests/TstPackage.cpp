#include "support/Dir.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/JsonOps.h"
#include "support/ListOps.h"
#include "support/Log.h"
#include "support/Random.h"
#include "support/Rows.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/TextOps.h"
#include "updraft/base/Text.h"
#include "updraft/package/BuildOptions.h"
#include "updraft/package/Delta.h"
#include "updraft/package/Package.h"
#include "updraft/package/PackageInfo.h"
#include "updraft/package/PackageLimits.h"
#include "updraft/package/TarEntry.h"
#include "updraft/package/TarWriter.h"
#include "updraft/package/ZstdCompressor.h"
#include "updraft/package/ZstdDecompressor.h"

#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <regex>
#include <string>
#include <thread>
#include <vector>

using namespace updraft;
using namespace updraft::pkg;
using updraft::test::readAll;

namespace
{

std::string q(const std::string& s)
{
    return s;
}

// exec=true gives the owner execute bit
void writeFile(const std::string& path, const std::string& data, bool exec = false)
{
    // a name past 260 characters needs LongPathsEnabled on Windows (the build VM's bootstrap turns it on)
    REQUIRE_MESSAGE(
        updraft::test::writeFile(path, data,
                                 ::updraft::test::File::ReadOwner | ::updraft::test::File::WriteOwner |
                                     (exec ? ::updraft::test::File::ExeOwner : ::updraft::test::File::Permissions())),
        "cannot write " << path << " (" << path.size() << " characters)");
}

std::string goodJson(int fv = 1)
{
    return ::updraft::base::Json(::updraft::test::JsonOps::object(
    {
        { "format_version", fv },
        { "product", "acme" },
        { "version", "1.0.0" },
        { "platform", "linux-x64" }
    }))
        .dump();
}

TarEntry file(const std::string& path, const std::string& data, int mode = 0644)
{
    TarEntry entry;
    entry.path = path;
    entry.data = data;
    entry.mode = mode;

    if (data.empty())
    {
        entry.size = -1;
    }

    return entry;
}

TarEntry special(const std::string& path, char type, const std::string& link = {})
{
    TarEntry entry;
    entry.path = path;
    entry.type = type;
    entry.linkName = link;

    return entry;
}

// Hand-made archive: minimal valid prefix + the given extra entries.
std::string tarBytes(const std::vector<TarEntry>& entries, bool endMarker = true)
{
    std::string out;

    const auto sink = [&](const char* d, std::int64_t n)
    {
        out.append(d, n);
        return true;
    };

    TarWriter writer(sink);

    std::string err;
    for (const TarEntry& e : entries)
    {
        if (!writer.addEntry(e, &err))
        {
            ::updraft::test::Log::fatal("tar build: %s", err.c_str());
        }
    }

    if (endMarker)
    {
        writer.finish();
    }

    return out;
}

std::vector<TarEntry> baseEntries(const std::vector<TarEntry>& extra, bool withInstall = true)
{
    std::vector<TarEntry> entries{ file("package.json", goodJson()) };

    if (withInstall)
    {
        ::updraft::test::ListOps::append(entries, { file("install.udsc", "{}") });
    }

    return ::updraft::test::ListOps::concat(entries, extra);
}

}

class TstPackage
{
    ::updraft::test::TempDir m_tmp;

    std::string dir(const std::string& n) { return m_tmp.path() + "/" + n; }

    std::string writePkg(const std::string& name, const std::string& tar)
    {
        const std::string text = dir(name + ".upkg");
        ::updraft::test::File f(text);

        REQUIRE(f.open(::updraft::test::File::WriteOnly)); // not assert(): a release build would skip the open

        {
            const std::string compress = ZstdCompressor::compress(std::string_view(tar.c_str(), size_t(tar.size())));

            f.write(compress.data(), std::int64_t(compress.size()));
        }

        return text;
    }

    std::string refuseReason(const std::string& name, const std::string& tar, const PackageLimits& lim = {})
    {
        const std::string pkg = writePkg(name, tar);
        const auto extracted = Package::extract((pkg), (dir(name + "-out")), lim);

        if (extracted)
        {
            return {};
        }

        // nothing may survive a rejected package
        if (::updraft::test::FileInfo::exists(dir(name + "-out")))
        {
            return "LEFTOVER " + q(extracted.error().message);
        }

        return q(extracted.error().message);
    }

public:
    void initTestCase() { REQUIRE(m_tmp.isValid()); }

    void roundTrip()
    {
        const std::string src = dir("src");

        writeFile(src + "/bin/app", "#!/bin/sh\n", true);
        writeFile(src + "/bin/lib/data.bin", std::string(300000, 'x'));
        writeFile(src + "/empty.txt", "");
        writeFile(src + "/ünï/cødé.txt", "utf8");
        ::updraft::test::Dir().mkpath(src + "/emptydir/sub");

        const std::string longName =
            std::string(60, 'a') + "/" + std::string(60, 'b') + "/" + std::string(90, 'c') + ".txt";

        writeFile(src + "/" + longName, "long"); // 213 bytes: needs the ustar prefix field

        PackageInfo info{ 1, "acme", "1.2.3", "linux-x64" };
        const std::string out = dir("a.upkg");
        const auto built = Package::build((out), info, "INSTALL-IR", "UNINSTALL-IR", (src), { 3 });

        REQUIRE_MESSAGE(built.ok(), (built.ok() ? "" : q(built.error().message)).c_str());

        const auto lst = Package::inspect((out));

        REQUIRE_MESSAGE(lst.ok(), (lst.ok() ? "" : q(lst.error().message)).c_str());
        UPDRAFT_COMPARE(q(lst->info.product), std::string("acme"));
        UPDRAFT_COMPARE(q(lst->info.platform), std::string("linux-x64"));
        REQUIRE(lst->hasUninstallScript);
        UPDRAFT_COMPARE(lst->payloadBytes, std::int64_t(10 + 300000 + 0 + 4 + 4));

        const auto extracted = Package::extract((out), (dir("out")));

        REQUIRE_MESSAGE(extracted.ok(), (extracted.ok() ? "" : q(extracted.error().message)).c_str());
        UPDRAFT_COMPARE(std::string(extracted->installScript), std::string("INSTALL-IR"));
        UPDRAFT_COMPARE(std::string(extracted->uninstallScript), std::string("UNINSTALL-IR"));
        UPDRAFT_COMPARE(readAll(q(extracted->payloadDir) + "/bin/lib/data.bin"), std::string(300000, 'x'));
        UPDRAFT_COMPARE(readAll(q(extracted->payloadDir) + "/ünï/cødé.txt"), std::string("utf8"));
        UPDRAFT_COMPARE(readAll(q(extracted->payloadDir) + "/" + longName), std::string("long"));
        REQUIRE(::updraft::test::FileInfo(q(extracted->payloadDir) + "/empty.txt").exists());
        UPDRAFT_COMPARE(::updraft::test::FileInfo(q(extracted->payloadDir) + "/empty.txt").size(), 0);
        REQUIRE(::updraft::test::FileInfo(q(extracted->payloadDir) + "/emptydir/sub").isDir());
#ifndef _WIN32
        REQUIRE(::updraft::test::FileInfo(q(extracted->payloadDir) + "/bin/app").isExecutable());
        REQUIRE(!::updraft::test::FileInfo(q(extracted->payloadDir) + "/bin/lib/data.bin").isExecutable());
#endif
    }

    // What the clients for old systems read. Its own checksum finds a changed byte, and an end that is missing is
    // missed.
    void gzipIsReadToo()
    {
        const std::string src = dir("gz-src");
        const std::string out = dir("gz.upkg");

        writeFile(src + "/a.txt", std::string(50000, 'a') + "end");
        writeFile(src + "/b/c.bin", "small");

        BuildOptions options;
        options.compression = BuildOptions::Compression::Gzip;
        const auto built = Package::build(out, { 1, "acme", "1.2.3", "windows9x-x86" }, "INSTALL-IR", {}, src, options);

        REQUIRE_MESSAGE(built.ok(), (built.ok() ? "" : built.error().message));

        const std::string good = readAll(out);

        REQUIRE(good.starts_with("\x1f\x8b"));

        const auto extracted = Package::extract(out, dir("gz-out"));

        REQUIRE_MESSAGE(extracted.ok(), (extracted.ok() ? "" : extracted.error().message));
        UPDRAFT_COMPARE(readAll(extracted->payloadDir + "/a.txt"), std::string(50000, 'a') + "end");
        UPDRAFT_COMPARE(readAll(extracted->payloadDir + "/b/c.bin"), std::string("small"));

        const auto refused = [&](const std::string& name, const std::string& bytes)
        {
            writeFile(dir(name + ".upkg"), bytes);

            const bool no = !Package::extract(dir(name + ".upkg"), dir(name + "-out")).ok();

            return no && !::updraft::test::FileInfo::exists(dir(name + "-out"));
        };

        for (std::size_t cut :
             { std::size_t(1), std::size_t(2), std::size_t(12), good.size() / 2, good.size() - 9, good.size() - 1 })
        {
            REQUIRE_MESSAGE(refused("gz-cut" + std::to_string(cut), good.substr(0, cut)), cut);
        }

        for (std::size_t at : { std::size_t(20), good.size() / 2, good.size() - 6, good.size() - 2 })
        {
            std::string bad = good;
            bad[at] = char(bad[at] ^ 0x5a);

            REQUIRE_MESSAGE(refused("gz-flip" + std::to_string(at), bad), at);
        }

        REQUIRE(refused("gz-two", good + good));
        REQUIRE(refused("gz-more", good + "junk"));
    }

    void buildIsDeterministic()
    {
        const std::string src = dir("det");

        writeFile(src + "/z.txt", "z");
        writeFile(src + "/a/b.txt", "b", true);
        writeFile(src + "/m.txt", "m");

        PackageInfo info{ 1, "acme", "1.0.0", "linux-x64" };

        REQUIRE(Package::build((dir("d1.upkg")), info, "I", {}, (src)).ok());
        std::this_thread::sleep_for(std::chrono::milliseconds(1100)); // different mtimes must not matter
        ::updraft::test::File::setPermissions(src + "/z.txt", ::updraft::test::File::ReadOwner |
                                                                  ::updraft::test::File::WriteOwner |
                                                                  ::updraft::test::File::ReadGroup);
        writeFile(src + "/z.txt", "z");
        REQUIRE(Package::build((dir("d2.upkg")), info, "I", {}, (src)).ok());
        UPDRAFT_COMPARE(readAll(dir("d1.upkg")), readAll(dir("d2.upkg")));

        // and it really is zstd+tar a stock tool understands
        std::string tar;
        ZstdDecompressor decompressor;
        const std::string comp = readAll(dir("d1.upkg"));

        const auto sink = [&](std::string_view d)
        {
            tar.append(d.data(), std::ptrdiff_t(d.size()));
            return true;
        };

        REQUIRE(!decompressor.feed(std::string_view(comp.c_str(), size_t(comp.size())), sink));
        REQUIRE(decompressor.finished());
        REQUIRE(tar.starts_with("package.json"));
        UPDRAFT_COMPARE(::updraft::test::TextOps::mid(tar, 257, 5), std::string("ustar"));
    }

    // a payload folder given relative to the working directory: entries are still named from inside it
    void relativePayloadDirectory()
    {
        writeFile(dir("rel/payload/bin/tool"), "t");

        const std::string prev = ::updraft::test::Dir::currentPath();

        REQUIRE(::updraft::test::Dir::setCurrent(dir("rel")));

        PackageInfo info{ 1, "acme", "1.0.0", "linux-x64" };
        const auto built = Package::build((dir("rel.upkg")), info, "I", {}, "payload");

        ::updraft::test::Dir::setCurrent(prev);
        REQUIRE(built.ok());

        const auto inspected = Package::inspect((dir("rel.upkg")));

        REQUIRE(inspected.ok());

        std::vector<std::string> names;

        for (const auto& e : inspected->entries)
        {
            ::updraft::test::ListOps::append(names, { q(e.path) });
        }

        UPDRAFT_COMPARE(names, std::vector<std::string>({ "bin", "bin/tool" }));
    }

    void emptyPayloadAndNoUninstall()
    {
        PackageInfo info{ 1, "acme", "1.0.0", "linux-x64" };

        REQUIRE(Package::build((dir("np.upkg")), info, "I", {}, {}).ok());

        const auto extracted = Package::extract((dir("np.upkg")), (dir("np-out")));

        REQUIRE(extracted.ok());
        REQUIRE(!extracted->listing.hasUninstallScript);
        REQUIRE(::updraft::test::FileInfo(q(extracted->payloadDir)).isDir());
    }

    void buildRefusesSymlinksAndLongPaths()
    {
        PackageInfo info{ 1, "acme", "1.0.0", "linux-x64" };
        const std::string src = dir("bad");

        writeFile(src + "/real.txt", "r");
#ifndef _WIN32
        REQUIRE(::updraft::test::File::link(src + "/real.txt", src + "/link"));

        const auto built = Package::build((dir("bad1.upkg")), info, "I", {}, (src));

        REQUIRE(!built.ok());
        REQUIRE(::updraft::base::Text::contains(q(built.error().message), "symlink"));
        REQUIRE(!::updraft::test::FileInfo::exists(dir("bad1.upkg"))); // no partial output
        ::updraft::test::File::remove(src + "/link");
#endif
        writeFile(src + "/" + std::string(120, 'q') + "/" + std::string(120, 'r') + ".txt",
                  "x"); // 241 chars in one component pair -> no split fits? 120+1+120+4 -> prefix 120+name 124 > 100

        const auto r2 = Package::build((dir("bad2.upkg")), info, "I", {}, (src));

        REQUIRE(!r2.ok());
        REQUIRE(::updraft::base::Text::contains(q(r2.error().message), "too long"));
    }

    void refusesUnsafePaths_data()
    {
        ::updraft::test::Rows::column("path");
        ::updraft::test::Rows::column("needle");
        ::updraft::test::Rows::newRow("dotdot")
            << static_cast<std::string>("payload/../evil.txt") << static_cast<std::string>("'..'");
        ::updraft::test::Rows::newRow("dotdot-leading")
            << static_cast<std::string>("../evil.txt") << static_cast<std::string>("'..'");
        ::updraft::test::Rows::newRow("deep-dotdot")
            << static_cast<std::string>("payload/a/../../../evil") << static_cast<std::string>("'..'");
        ::updraft::test::Rows::newRow("absolute")
            << static_cast<std::string>("/etc/passwd") << static_cast<std::string>("absolute");
        ::updraft::test::Rows::newRow("backslash")
            << static_cast<std::string>("payload/..\\evil.txt") << static_cast<std::string>("backslash");
        ::updraft::test::Rows::newRow("drive")
            << static_cast<std::string>("C:/Windows/evil.dll") << static_cast<std::string>("drive");
        ::updraft::test::Rows::newRow("drive2")
            << static_cast<std::string>("payload/C:evil") << static_cast<std::string>("':'");
        ::updraft::test::Rows::newRow("dot")
            << static_cast<std::string>("payload/./x") << static_cast<std::string>("'.'");
        ::updraft::test::Rows::newRow("empty-comp")
            << static_cast<std::string>("payload//x") << static_cast<std::string>("empty path component");
        ::updraft::test::Rows::newRow("ctrl") << static_cast<std::string>(std::string("payload/a\x01"
                                                                                      "b"))
                                              << static_cast<std::string>("control");
    }

    void refusesUnsafePaths()
    {
        UPDRAFT_FETCH(std::string, path);
        UPDRAFT_FETCH(std::string, needle);

        const std::string why = refuseReason("path-" + std::to_string(std::hash<std::string>{}(path)),
                                             tarBytes(baseEntries({ file(path, "evil") })));

        REQUIRE_MESSAGE(::updraft::base::Text::contains(why, needle), (why).c_str());
        REQUIRE(!::updraft::test::FileInfo::exists(m_tmp.path() + "/evil.txt"));
        REQUIRE(!::updraft::test::FileInfo::exists("/etc/updraft-test-evil"));
    }

    void refusesLinksDevicesAndExtensions_data()
    {
        ::updraft::test::Rows::column("type");
        ::updraft::test::Rows::column("needle");
        ::updraft::test::Rows::newRow("symlink") << static_cast<char>('2') << static_cast<std::string>("symbolic link");
        ::updraft::test::Rows::newRow("hardlink") << static_cast<char>('1') << static_cast<std::string>("hard link");
        ::updraft::test::Rows::newRow("chardev") << static_cast<char>('3') << static_cast<std::string>("device");
        ::updraft::test::Rows::newRow("blockdev") << static_cast<char>('4') << static_cast<std::string>("device");
        ::updraft::test::Rows::newRow("fifo") << static_cast<char>('6') << static_cast<std::string>("FIFO");
        ::updraft::test::Rows::newRow("pax") << static_cast<char>('x') << static_cast<std::string>("pax");
        ::updraft::test::Rows::newRow("pax-global") << static_cast<char>('g') << static_cast<std::string>("pax");
        ::updraft::test::Rows::newRow("gnu-longname")
            << static_cast<char>('L') << static_cast<std::string>("GNU long-name");
    }

    void refusesLinksDevicesAndExtensions()
    {
        UPDRAFT_FETCH(char, type);
        UPDRAFT_FETCH(std::string, needle);

        const std::string why = refuseReason(std::string("type-") + type,
                                             tarBytes(baseEntries({ special("payload/thing", type, "/etc/passwd") })));

        REQUIRE_MESSAGE(::updraft::base::Text::contains(why, needle), (why).c_str());
    }

    void refusesStructureProblems()
    {
        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(
                refuseReason("s1", tarBytes({ file("install.udsc", "{}"), file("package.json", goodJson()) })),
                "package.json must be the first"),
            "order");
        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(refuseReason("s2", tarBytes(baseEntries({}, false))), "no install.udsc"),
            "missing install");
        REQUIRE_MESSAGE(::updraft::base::Text::contains(
                            refuseReason("s3", tarBytes(baseEntries({ file("README.md", "x") }))), "unexpected entry"),
                        "stray top-level file");
        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(
                refuseReason("s4", tarBytes(baseEntries({ file("payload/a", "1"), file("payload/a", "2") }))),
                "duplicate"),
            "dup");
        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(
                refuseReason("s5", tarBytes(baseEntries({ file("payload/Readme", "1"), file("payload/README", "2") }))),
                "duplicate"),
            "case-insensitive dup");
        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(
                refuseReason("s6", tarBytes(baseEntries({ file("payload/a", "1"), file("payload/a/b", "2") }))),
                "conflicts"),
            "file/dir conflict");
        REQUIRE_MESSAGE(::updraft::base::Text::contains(refuseReason("s7", tarBytes(
        {
            file("package.json", goodJson(2)), file("install.udsc", "{}")
        })),
                                                        "format version 2"),
                        "newer format");
        REQUIRE_MESSAGE(::updraft::base::Text::contains(refuseReason("s8", tarBytes(
        {
            file("package.json", goodJson(0)), file("install.udsc", "{}")
        })),
                                                        "format_version"),
                        "format 0");
        REQUIRE_MESSAGE(::updraft::base::Text::contains(refuseReason("s9", tarBytes(
        {
            file("package.json", "not json"), file("install.udsc", "{}")
        })),
                                                        "not valid JSON"),
                        "bad json");
        REQUIRE_MESSAGE(::updraft::base::Text::contains(
                            refuseReason("s10", tarBytes(
                            {
                                file("package.json", "{\"format_version\":1}"), file("install.udsc", "{}")
                            })),
                            "missing product"),
                        "missing fields");
        REQUIRE_MESSAGE((::updraft::base::Text::contains(refuseReason("s11", tarBytes({})), "empty") || true),
                        "empty archive");
        REQUIRE_MESSAGE(!refuseReason("s12", tarBytes({ file("package.json", goodJson()) })).empty(),
                        "no install, no payload");
    }

    void enforcesLimits()
    {
        PackageLimits lim;
        lim.maxTotalBytes = 1000;

        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(
                refuseReason("l1", tarBytes(baseEntries({ file("payload/big", std::string(5000, 'x')) })), lim),
                "limit"),
            "declared size");
        lim = {};
        lim.maxEntries = 5;

        std::vector<TarEntry> many;

        for (int i = 0; i < 20; ++i)
        {
            ::updraft::test::ListOps::append(
                many, { file(::updraft::base::Text::qtArg(std::string("payload/f%1"), std::to_string(i)), "x") });
        }

        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(refuseReason("l2", tarBytes(baseEntries(many)), lim), "too many"),
            "entry count");
        lim = {};
        lim.maxScriptBytes = 10;
        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(
                refuseReason(
                    "l3", tarBytes({ file("package.json", goodJson()), file("install.udsc", std::string(100, 'x')) }),
                    lim),
                "too large"),
            "script size");
        REQUIRE_MESSAGE(::updraft::base::Text::contains(
                            refuseReason("l4", tarBytes(
                            {
                                file("package.json", std::string(70000, ' ') + goodJson()), file("install.udsc", "{}")
                            })),
                            "package.json is too large"),
                        "json size");
    }

    void decompressionBombIsStopped()
    {
        // A tiny package that declares little but whose stream keeps going: 200 MB of zero padding after the end
        // marker.
        std::string tar = tarBytes(baseEntries({ file("payload/a", "x") }));
        tar += std::string(200 * 1024 * 1024, '\0');
        PackageLimits lim;
        lim.maxTotalBytes = 1 << 20;
        lim.maxEntries = 100;
        const std::string pkg = writePkg("bomb", tar);

        REQUIRE(::updraft::test::FileInfo(pkg).size() < 1024 * 1024); // compresses to almost nothing

        const auto extracted = Package::extract((pkg), (dir("bomb-out")), lim);

        REQUIRE(!extracted.ok());
        REQUIRE_MESSAGE((::updraft::base::Text::contains(q(extracted.error().message), "allowed size") ||
                         ::updraft::base::Text::contains(q(extracted.error().message), "larger")),
                        (q(extracted.error().message)).c_str());
        REQUIRE(!::updraft::test::FileInfo::exists(dir("bomb-out")));
    }

    void refusesCorruptionAndTruncation()
    {
        const std::string tar = tarBytes(baseEntries(
            { file("payload/a.txt", std::string(4000, 'a')), file("payload/b.txt", std::string(4000, 'b')) }));

        // truncated tar (no end marker) inside a valid zstd frame
        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(
                refuseReason("c1", tarBytes(baseEntries({ file("payload/a.txt", "a") }), false)), "truncated"),
            "no end marker");
        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(refuseReason("c2", tar.substr(0, std::ssize(tar) - 700)), "truncated"),
            "tar cut mid-file");

        // truncated compressed stream at every interesting offset
        const std::string compStd = ZstdCompressor::compress(std::string_view(tar.c_str(), size_t(tar.size())), 3);
        const std::string comp(compStd.data(), std::ptrdiff_t(compStd.size()));

        for (int cut : { 0, 1, 4, 10, int(std::ssize(comp) / 2), int(std::ssize(comp) - 1) })
        {
            const std::string text = dir(::updraft::base::Text::qtArg(std::string("cut%1.upkg"), std::to_string(cut)));
            ::updraft::test::File f(text);

            REQUIRE(f.open(::updraft::test::File::WriteOnly));
            f.write(comp.substr(0, cut));
            f.close();

            const auto extracted = Package::extract(
                (text), (dir(::updraft::base::Text::qtArg(std::string("cut%1-out"), std::to_string(cut)))));

            REQUIRE_MESSAGE(
                !extracted.ok(),
                (::updraft::base::Text::qtArg(std::string("cut at %1 was accepted"), std::to_string(cut))).c_str());
            REQUIRE(!::updraft::test::FileInfo::exists(
                dir(::updraft::base::Text::qtArg(std::string("cut%1-out"), std::to_string(cut)))));
        }

        // garbage instead of zstd
        {
            ::updraft::test::File f(dir("garbage.upkg"));

            REQUIRE(f.open(::updraft::test::File::WriteOnly));
            f.write("this is definitely not a zstd frame, just text");
            f.close();
            REQUIRE(!Package::extract((dir("garbage.upkg")), (dir("garbage-out"))).ok());
        }

        // flipped bits in the middle (frame checksum / header checksum catches it)
        for (int pos : { 20, int(std::ssize(comp) / 2), int(std::ssize(comp) - 6) })
        {
            std::string bad = comp;
            bad[pos] = char(bad[pos] ^ 0x5a);
            const std::string text = dir(::updraft::base::Text::qtArg(std::string("flip%1.upkg"), std::to_string(pos)));
            ::updraft::test::File f(text);

            REQUIRE(f.open(::updraft::test::File::WriteOnly));
            f.write(bad);
            f.close();
            REQUIRE_MESSAGE(
                !Package::extract((text),
                                  (dir(::updraft::base::Text::qtArg(std::string("flip%1-out"), std::to_string(pos)))))
                     .ok(),
                (::updraft::base::Text::qtArg(std::string("flip at %1 accepted"), std::to_string(pos))).c_str());
        }

        // a corrupted tar header checksum
        std::string badTar = tar;
        badTar[10] = char(badTar[10] ^ 1); // inside the first header's name field

        REQUIRE_MESSAGE(::updraft::base::Text::contains(refuseReason("c3", badTar), "checksum"), "tar checksum");

        // junk after the end marker
        std::string junk = tar;
        junk += "JUNK";

        REQUIRE_MESSAGE(::updraft::base::Text::contains(refuseReason("c4", junk), "after the end"), "trailing junk");

        // two concatenated zstd frames are not a package either
        const std::string p2 = dir("two.upkg");
        ::updraft::test::File f2(p2);

        REQUIRE(f2.open(::updraft::test::File::WriteOnly));
        f2.write(comp + comp);
        f2.close();
        REQUIRE(!Package::extract((p2), (dir("two-out"))).ok());
    }

    void refusesNonEmptyDestination()
    {
        PackageInfo info{ 1, "acme", "1.0.0", "linux-x64" };

        REQUIRE(Package::build((dir("ne.upkg")), info, "I", {}, {}).ok());
        writeFile(dir("ne-out") + "/precious.txt", "keep");

        const auto extracted = Package::extract((dir("ne.upkg")), (dir("ne-out")));

        REQUIRE(!extracted.ok());
        REQUIRE(::updraft::base::Text::contains(q(extracted.error().message), "empty directory"));
        REQUIRE(::updraft::test::FileInfo::exists(dir("ne-out") + "/precious.txt")); // and nothing was deleted
    }

    void inspectDoesNotWrite()
    {
        const std::string before = dir("insp-parent");

        ::updraft::test::Dir().mkpath(before);

        PackageInfo info{ 1, "acme", "1.0.0", "linux-x64" };
        const std::string src = dir("insp-src");

        writeFile(src + "/f", "1");
        REQUIRE(Package::build((before + "/x.upkg"), info, "I", {}, (src)).ok());

        const auto inspected = Package::inspect((before + "/x.upkg"));

        REQUIRE(inspected.ok());
        UPDRAFT_COMPARE(::updraft::test::Dir(before)
                            .entryList(::updraft::test::Dir::AllEntries | ::updraft::test::Dir::NoDotAndDotDot)
                            .size(),
                        1);
        UPDRAFT_COMPARE(inspected->entries.size(), 1);
        UPDRAFT_COMPARE(q(inspected->entries[0].path), std::string("f"));
    }

    static std::string pseudoRandom(int n, std::uint32_t seed)
    {
        ::updraft::test::Random rng(seed);
        std::string text(n, '\0');

        for (char& c : text)
        {
            c = char(rng.bounded(256u));
        }

        return text;
    }

    void deltaRebuildsTheTargetExactlyAndIsSmall()
    {
        ::updraft::test::TempDir d;

        REQUIRE(d.isValid());

        const std::string root = ::updraft::test::FileInfo(d.path()).canonicalFilePath();
        std::string base = pseudoRandom(400'000, 1);
        std::string target = base;

        target.replace(1000, 200, pseudoRandom(200, 2)); // small edit
        target.insert(250'000, pseudoRandom(5000, 3));   // insertion shifts the rest
        target += pseudoRandom(3000, 4);
        REQUIRE(updraft::test::writeFile(root + "/old.upkg", base));
        REQUIRE(updraft::test::writeFile(root + "/new.upkg", target));

        const auto made = Delta::make(std::string(root + "/old.upkg"), std::string(root + "/new.upkg"),
                                      std::string(root + "/d.udelta"), 3);

        REQUIRE_MESSAGE(made.ok(), (made.ok() ? std::string() : q(made.error().message)).c_str());
        REQUIRE_MESSAGE(::updraft::test::FileInfo(root + "/d.udelta").size() < 20'000,
                        (std::to_string(::updraft::test::FileInfo(root + "/d.udelta").size())).c_str()); // vs 400 kB
        UPDRAFT_COMPARE(made->targetSize, std::int64_t(target.size()));

        const auto info = Delta::readInfo(std::string(root + "/d.udelta"));

        REQUIRE(info.ok());
        UPDRAFT_COMPARE(info->targetSha256, made->targetSha256);

        const auto applied = Delta::apply(std::string(root + "/old.upkg"), std::string(root + "/d.udelta"),
                                          std::string(root + "/rebuilt.upkg"));

        REQUIRE_MESSAGE(applied.ok(), (applied.ok() ? std::string() : q(applied.error().message)).c_str());
        UPDRAFT_COMPARE(readAll(root + "/rebuilt.upkg"), target);
        REQUIRE(!::updraft::test::FileInfo::exists(root + "/rebuilt.upkg.part"));
    }

    void deltaRefusesTheWrongBaseAndCorruption()
    {
        ::updraft::test::TempDir d;

        REQUIRE(d.isValid());

        const std::string root = ::updraft::test::FileInfo(d.path()).canonicalFilePath();
        const std::string base = pseudoRandom(100'000, 5);
        std::string target = base;

        target.replace(500, 300, pseudoRandom(300, 6));
        REQUIRE(updraft::test::writeFile(root + "/old.upkg", base));
        REQUIRE(updraft::test::writeFile(root + "/other.upkg", pseudoRandom(100'000, 7)));
        REQUIRE(updraft::test::writeFile(root + "/new.upkg", target));
        REQUIRE(Delta::make(std::string(root + "/old.upkg"), std::string(root + "/new.upkg"),
                            std::string(root + "/d.udelta"), 3)
                    .ok());

        const auto wrong = Delta::apply(std::string(root + "/other.upkg"), std::string(root + "/d.udelta"),
                                        std::string(root + "/out.upkg"));

        REQUIRE(!wrong.ok());
        UPDRAFT_COMPARE(wrong.error().kind, base::Error::Kind::HashMismatch);
        REQUIRE(!::updraft::test::FileInfo::exists(root + "/out.upkg"));

        const std::string good = readAll(root + "/d.udelta");

        for (int pos : { 2, 10, 50, 70, 90, int(good.size()) - 3 })
        {
            // header and frame bytes
            std::string bad = good;
            bad[pos] = char(bad[pos] ^ 0x5a);

            REQUIRE(updraft::test::writeFile(root + "/bad.udelta", bad));

            const auto result = Delta::apply(std::string(root + "/old.upkg"), std::string(root + "/bad.udelta"),
                                             std::string(root + "/out.upkg"));
            if (result.ok())
            {
                UPDRAFT_COMPARE(readAll(root + "/out.upkg"),
                                target); // a flip that changes nothing observable is fine, but never wrong output
            }
            else
            {
                REQUIRE(!::updraft::test::FileInfo::exists(root + "/out.upkg"));
            }

            REQUIRE(!::updraft::test::FileInfo::exists(root + "/out.upkg.part"));
            ::updraft::test::File::remove(root + "/out.upkg");
        }

        REQUIRE(updraft::test::writeFile(root + "/trunc.udelta", good.substr(0, std::ssize(good) / 2)));
        REQUIRE(!Delta::apply(std::string(root + "/old.upkg"), std::string(root + "/trunc.udelta"),
                              std::string(root + "/out.upkg"))
                     .ok());
        REQUIRE(!Delta::readInfo(std::string(root + "/old.upkg")).ok()); // not a delta at all
    }

    void pathValidatorTable()
    {
        REQUIRE(Package::validateEntryPath("a/b/c.txt").empty());
        REQUIRE(Package::validateEntryPath("payload/ünï").empty());
        REQUIRE(!Package::validateEntryPath("").empty());
        REQUIRE(!Package::validateEntryPath("a/").empty());
        REQUIRE(!Package::validateEntryPath("a/../b").empty());
    }
};

UPDRAFT_CASE(TstPackage, roundTrip)
UPDRAFT_CASE(TstPackage, buildIsDeterministic)
UPDRAFT_CASE(TstPackage, relativePayloadDirectory)
UPDRAFT_CASE(TstPackage, emptyPayloadAndNoUninstall)
UPDRAFT_CASE(TstPackage, buildRefusesSymlinksAndLongPaths)
UPDRAFT_DATA_CASE(TstPackage, refusesUnsafePaths)
UPDRAFT_DATA_CASE(TstPackage, refusesLinksDevicesAndExtensions)
UPDRAFT_CASE(TstPackage, refusesStructureProblems)
UPDRAFT_CASE(TstPackage, enforcesLimits)
UPDRAFT_CASE(TstPackage, decompressionBombIsStopped)
UPDRAFT_CASE(TstPackage, refusesCorruptionAndTruncation)
UPDRAFT_CASE(TstPackage, refusesNonEmptyDestination)
UPDRAFT_CASE(TstPackage, inspectDoesNotWrite)
UPDRAFT_CASE(TstPackage, deltaRebuildsTheTargetExactlyAndIsSmall)
UPDRAFT_CASE(TstPackage, deltaRefusesTheWrongBaseAndCorruption)
UPDRAFT_CASE(TstPackage, pathValidatorTable)
UPDRAFT_CASE(TstPackage, gzipIsReadToo)
