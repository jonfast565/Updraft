// Deterministic mutation fuzzing of what the small client reads: the owner's settings and its own record, which nobody
// signed, and StuffIt archives. A damaged one is refused or read as a valid one; it never crashes and never comes back
// half read.
#include "../legacy/BoxMachine.h"
#include "../legacy/MemorySink.h"
#include "../legacy/MemoryStream.h"
#include "../legacy/SitBuilder.h"
#include "../legacy/SitSamples.h"
#include "FuzzSupport.h"
#include "support/RootText.h"
#include "support/Test.h"
#include "updraft/base/PathBuilder.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Download.h"
#include "updraft/legacy/InstallerBox.h"
#include "updraft/legacy/OwnFile.h"
#include "updraft/legacy/PackManFiles.h"
#include "updraft/legacy/Product.h"
#include "updraft/legacy/RiscOsFileType.h"
#include "updraft/legacy/SettingsBook.h"
#include "updraft/legacy/State.h"

using namespace updraft;

namespace
{

const std::string kSettings = R"({"root_certificate":")" UPDRAFT_TEST_ROOT
                              R"(","source":{"kind":"https","url":"file:///D:/updates"},"policy_path":"channels.json",
 "min_policy_serial":3,"machine_id":"m1","host_groups":["lab"],"install_mode":"ask","external_installers":{"enabled":true},"portal":{"enabled":false},
 "products":[{"name":"fix","channel":"beta","tag_prefix":"v","install_mode":"auto","health_check":["C:\\A\\a.exe","/q"],"health_check_timeout_ms":5000}],
 "install_schedule":{"at":"03:00","duration_minutes":60,"days":["sat"]},"maintenance_window":{"start":"22:00","end":"04:00"},"proxy":"http://a:b@gate:8080"})";

const std::string kRecord =
    R"({"format":1,"policies":{"format":1,"last":"pat","accounts":{"pat":{"serial":7,"sha256":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}}},
 "products":{"fix":{"installed":"1.0.0","previous":"0.9.0","skipped":"1.2.0","offered":"1.2.0","since":"2026-12-20T10:00:00Z","channel":"beta","later":{"version":"1.2.0","at":"2026-12-24T10:00:00Z"},"restart_asked":"2026-12-20T10:00:00Z","last":{"result":"failed","version":"1.1.0","at":"2026-12-21T10:00:00Z","message":"Ended with code 1"}}}})";

}

class TstFuzzLegacy
{
public:
    // What the settings window reads, and any way somebody clicks and types through it. What it would save is an edit
    // the client can read.
    void settingsWindow()
    {
        using Book = legacy::SettingsBook;
        test::Random rng(0x5B00);
        const std::string shown =
            R"({"fleet":true,"https":true,"paths":"classic","settings":{"version":"v","rows":[{"path":"install_mode","source":"fleet","value":"ask","fleet":"ask"},{"path":"products","source":"here","value":[{"name":"fix","channel":"beta"}]},
            {"path":"proxy","source":"here","value":{"kind":"http","host":"gate","port":8080,"user":"a","password":{"kept":true}}},{"path":"scripts.interpreters","source":"kept","value":["cmd"]},{"path":"install_schedule","source":"default"},{"path":"undo_window_hours","source":"default","value":72}]}})";
        Book whole(legacy::Charset::Name::Windows1252);

        whole.read(shown);
        REQUIRE(whole.lines().size() > 3);

        const auto any = [&rng](std::size_t below)
        {
            return int(rng.bounded(int(below) + 1));
        };

        std::string why;
        for (int i = 0; i < kTextIters / 6; ++i)
        {
            Book book(legacy::Charset::Name::MacRoman);

            book.read(i % 4 == 0 ? shown : mutate(rng, shown));

            for (int step = 0; step < 12; ++step)
            {
                book.choose(any(book.lines().size()) - 1);

                const auto field = book.field();

                if (field.control == Book::Control::Check)
                {
                    book.check(!field.on);
                }

                if (field.control == Book::Control::Choice && !field.choices.empty())
                {
                    book.pick(any(field.choices.size() - 1));
                }

                if (field.control == Book::Control::Text)
                {
                    book.type(mutate(rng, "10.0.0.1:80, mon"));
                }

                book.about();

                auto all = book.buttons();

                REQUIRE(all.size() <= std::size_t(Book::kMostButtons));

                if (step % 5 == 4)
                {
                    all = book.foot();
                }

                const int n = any(all.size());
                if (n < int(all.size()) && all[std::size_t(n)].can && all[std::size_t(n)].what != Book::Do::Save &&
                    all[std::size_t(n)].what != Book::Do::Join && all[std::size_t(n)].what != Book::Do::Choose)
                {
                    book.press(all[std::size_t(n)].what);
                }
            }

            if (book.waiting() > 0)
            {
                REQUIRE_MESSAGE(settings::SettingsEdit::parse(book.changes(), &why), why);
            }

            book.joining(mutate(rng, kSettings));
        }
    }

    void settings()
    {
        const legacy::Paths paths(legacy::Paths::Style::Windows);
        std::string why;

        REQUIRE_MESSAGE(legacy::Config::fromJson(kSettings, paths, &why), why);

        test::Random rng(0x95);
        int refused = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            why.clear();

            const auto config = legacy::Config::fromJson(mutate(rng, kSettings), paths, &why);

            if (!config)
            {
                ++refused;
                REQUIRE(!why.empty());
                continue;
            }

            REQUIRE(!config->products.empty());
            REQUIRE(config->updates.text().size() >= 2);

            for (const legacy::Product& p : config->products)
            {
                REQUIRE(legacy::Paths::validName(p.name));
            }
        }

        REQUIRE(refused > kTextIters / 2);
    }

    // A name a system can have comes back out of a path as it went in, and a full path of RISC OS is the sum of its
    // parts.
    void packMansRecords()
    {
        using Files = legacy::PackManFiles;

        test::Random rng(0x3b);
        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string status = mutate(rng, "SciCalc\t2.10\tinstalled\t\ta\n");
            const std::string paths = mutate(rng, "Apps = <Boot$Dir>.^.Apps\nRiscPkg = <Packages$Dir>.Info.@\n");
            const std::string list = mutate(rng, "Apps.\nApps.!SciCalc.!Run\nRiscPkg.Copyright\n");
            Files files;

            const auto l1 = [&](const std::string& name)
            {
                return std::optional(name == "Status" ? status : name == "Paths" ? paths : list);
            };

            const auto l2 = [](const std::string& path)
            {
                return path;
            };

            const bool read = files.load({ l1, l2 });

            REQUIRE((read || !files.refusal("anything").empty()));
            legacy::RiscOsFileType::of(legacy::RiscOsFileType::plain(mutate(rng, "!Run,feb")));
        }
    }

    void pathsOfAllSystems()
    {
        using base::PathBuilder;
        using base::PathStyle;

        test::Random rng(0x3a);
        int taken = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string name = mutate(rng, "Read me.v1.txt");
            const std::string text = mutate(rng, "SDFS::RISCOSpi.$.Apps.!Updraft.config/jsn");

            for (const PathStyle style :
                 { PathStyle::Posix, PathStyle::Windows, PathStyle::Classic, PathStyle::RiscOs })
            {
                const PathBuilder& paths = PathBuilder::of(style);

                paths.fromScript(text);
                paths.toScript(text);

                if (paths.problemOf(name).empty())
                {
                    ++taken;
                    REQUIRE(paths.nameOf(paths.join("top", name)) == name);
                }
            }

            const PathBuilder& riscos = PathBuilder::of(PathStyle::RiscOs);
            if (riscos.absolute(text) && !riscos.isTop(text))
            {
                REQUIRE(riscos.join(riscos.folderOf(text), riscos.nameOf(text)) == text);
                REQUIRE(riscos.fromScript(riscos.toScript(text)) == text);
            }
        }

        REQUIRE(taken > kTextIters / 2);
    }

    // What a server says before a file, and the address the owner typed.
    void answers()
    {
        const std::string head =
            "HTTP/1.1 200 OK\r\nServer: x\r\nContent-Type: application/octet-stream\r\nContent-Length: 1234";
        const legacy::Paths paths(legacy::Paths::Style::Classic);
        test::Random rng(0x70);
        int refused = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            std::string why;

            const auto length = legacy::Download::length(mutate(rng, head), &why);
            if (length)
            {
                REQUIRE(*length >= -1);
            }
            else
            {
                ++refused;
                REQUIRE(!why.empty());
            }

            legacy::Download::gopherError(mutate(rng, std::string("3Not here\t\terror.host\t1\r\n.\r\n")));
            why.clear();

            const auto address = legacy::Address::parse(
                mutate(rng, std::string(i % 2 ? "gopher://server:7070/1/my%20files" : "http://server:81/updates")),
                paths, &why);

            if (!address)
            {
                REQUIRE(!why.empty());
                continue;
            }

            const std::string asked = address->under("a b").path(); // one line, whatever was typed
            if (address->kind() != legacy::Address::Kind::Folder)
            {
                REQUIRE(asked.find_first_of("\r\n\t") == std::string::npos);
            }
        }

        REQUIRE(refused > kTextIters / 10);
    }

    void record()
    {
        std::string why;
        const auto good = legacy::State::fromJson(kRecord, &why);

        REQUIRE_MESSAGE(good, why);
        REQUIRE(legacy::State::fromJson(good->toJson(), &why)->toJson() == good->toJson());

        test::Random rng(0x98);
        int refused = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            why.clear();

            const auto state = legacy::State::fromJson(mutate(rng, kRecord), &why);

            if (!state)
            {
                ++refused;
                REQUIRE(!why.empty());
                continue;
            }

            const auto again =
                legacy::State::fromJson(state->toJson(), &why); // what was accepted can be written and read again

            REQUIRE_MESSAGE(again, why);
            UPDRAFT_COMPARE(again->toJson(), state->toJson());
        }

        REQUIRE(refused > kTextIters / 4);
    }

    // The list at the end of an installer. A damaged one is refused, or what comes out is the package all the same.
    void installers()
    {
        const std::string program = "the program";
        const std::string package(3000, 'p');

        const auto part = [](const std::string& platform, const std::string& bytes)
        {
            return "{\"platform\":\"" + platform + "\",\"size\":" + std::to_string(bytes.size()) + ",\"sha256\":\"" +
                   base::Crypto::sha256Hex(bytes) + "\"}";
        };

        const std::string list =
            "{\"version\":\"1.0.0\",\"parts\":[" + part("", program) + "," + part("windows9x-x86", package) + "]}";
        const std::string length = std::to_string(list.size());
        const std::string end = list + std::string(8 - length.size(), '0') + length + "UPDRAFT-BOX-1\n";
        test::Random rng(0xB0);
        int refused = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            test::BoxMachine m(i == 0  ? program + package + end
                               : i % 2 ? program + package + mutate(rng, end)
                                       : mutate(rng, program + package + end));
            legacy::InstallerBox box(m, "SETUP.EXE");
            std::string why = box.open();
            why = why.empty() ? box.take("windows9x-x86", "UPDRAFT.UPK") : why;

            refused += !why.empty();
            REQUIRE((i > 0 || why.empty()));
            REQUIRE(m.copied == (why.empty() ? package : std::string()));
        }

        REQUIRE(refused > kTextIters / 2);
    }

    // The packed bytes on their own, with a checksum that fits what comes out or not: each method sees every kind of
    // nonsense.
    void packedBytes()
    {
        using test::SitBuilder, test::SitSamples;
        const std::string plain = SitSamples::plain();
        test::Random rng(0x0f);
        int refused = 0;
        int tried = 0;

        for (const SitSamples::Packed& p : SitSamples::kPacked)
        {
            for (int i = 0; i < kBinaryIters; ++i, ++tried)
            {
                refused += attempt(
                    SitBuilder().file("x", p.method, mutate(rng, SitSamples::bytes(p.base64)), plain).done(), &plain);
            }
        }

        REQUIRE(refused > tried * 9 / 10);
    }

    void archives()
    {
        const std::string demo = test::SitSamples::bytes(test::SitSamples::kDemo);
        const std::string old =
            test::SitBuilder()
                .folder("f")
                .file("a", 3, test::SitSamples::bytes(test::SitSamples::kPacked[2].base64), test::SitSamples::plain())
                .end()
                .done();
        test::Random rng(0x51);
        int refused = 0;

        for (int i = 0; i < kBinaryIters; ++i)
        {
            refused += attempt(mutate(rng, i % 2 ? demo : old), nullptr);
        }

        REQUIRE(refused > kBinaryIters * 8 / 10);

        for (int i = 0; i < kTextIters; ++i)
        {
            attempt(headerChanged(rng, demo), nullptr);
        }
    }

private:
    // Some bytes of the archive's start and its only entry changed, and the entry's checksum put right again.
    static std::string headerChanged(test::Random& rng, std::string s)
    {
        constexpr std::size_t kEntry = 114;
        constexpr std::size_t kChecksum = kEntry + 32;
        constexpr std::size_t kHeader = 52;

        for (int n = 1 + int(rng.bounded(3u)); n > 0; --n)
        {
            s[80 + rng.bounded(140u)] = char(rng.bounded(4u) ? rng.bounded(256u) : 255);
        }

        s[kChecksum] = s[kChecksum + 1] = 0;

        const std::uint16_t crc = test::SitBuilder::crc(s.substr(kEntry, kHeader));

        s[kChecksum] = char(crc >> 8);
        s[kChecksum + 1] = char(crc & 255);
        return s;
    }

    // 1 when it was refused. What was not refused is whole: every file as long as its header says, and `plain` when
    // that is known.
    static int attempt(const std::string& archive, const std::string* plain)
    {
        test::MemoryStream in(archive);
        test::MemorySink sink;
        legacy::StuffIt::Limits limits;
        limits.bytes = 4 << 20;

        if (!legacy::StuffIt::unpack(in, sink, limits).empty())
        {
            return 1;
        }

        for (const auto& [path, e] : sink.entries)
        {
            REQUIRE(sink.forks[path].size() == e.dataSize);
            REQUIRE(sink.forks[path + "/rsrc"].size() == e.resourceSize);

            if (plain && !e.folder)
            {
                REQUIRE(sink.forks[path] == *plain);
            }
        }

        return 0;
    }
};

UPDRAFT_CASE(TstFuzzLegacy, settings)
UPDRAFT_CASE(TstFuzzLegacy, settingsWindow)
UPDRAFT_CASE(TstFuzzLegacy, packMansRecords)
UPDRAFT_CASE(TstFuzzLegacy, pathsOfAllSystems)
UPDRAFT_CASE(TstFuzzLegacy, answers)
UPDRAFT_CASE(TstFuzzLegacy, record)
UPDRAFT_CASE(TstFuzzLegacy, installers)
UPDRAFT_CASE(TstFuzzLegacy, packedBytes)
UPDRAFT_CASE(TstFuzzLegacy, archives)
