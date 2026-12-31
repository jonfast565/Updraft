// StuffIt archives: what a real one and each way of packing unpack to, and that anything damaged or odd is refused with
// a reason.
#include "../../libs/stuffit/src/stuffit/Method13Tables.h"
#include "MemorySink.h"
#include "MemoryStream.h"
#include "SitBuilder.h"
#include "SitSamples.h"
#include "support/Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/legacy/Payload.h"
#include "updraft/stuffit/StuffIt.h"
#include "updraft/stuffit/StuffItWriter.h"

#include <cstring>

using namespace updraft;
using legacy::StuffIt;
using legacy::StuffItWriter;
using test::MemorySink;
using test::SitBuilder;
using test::SitSamples;

class TstStuffIt
{
    static std::string unpack(const std::string& archive, MemorySink& to, const StuffIt::Limits& limits = {})
    {
        test::MemoryStream in(archive);

        return StuffIt::unpack(in, to, limits);
    }

    static std::string refused(const std::string& archive, const StuffIt::Limits& limits = {})
    {
        MemorySink sink;

        return unpack(archive, sink, limits);
    }

    static bool contains(const std::string& s, std::string_view part) { return s.find(part) != std::string::npos; }

public:
    void oneMadeByDropStuff()
    {
        MemorySink sink;
        int ticks = 0;
        test::MemoryStream in(SitSamples::bytes(SitSamples::kDemo));

        const auto tick = [&ticks]
        {
            ++ticks;
        };

        UPDRAFT_COMPARE(StuffIt::unpack(in, sink, {}, tick), std::string());
        UPDRAFT_COMPARE(sink.ended, std::vector<std::string>{ "Demo" });
        UPDRAFT_COMPARE(base::Crypto::sha256Hex(sink.forks["Demo"]), std::string(SitSamples::kDemoData));
        UPDRAFT_COMPARE(base::Crypto::sha256Hex(sink.forks["Demo/rsrc"]), std::string(SitSamples::kDemoResources));

        const StuffIt::Entry& entry = sink.entries["Demo"];

        UPDRAFT_COMPARE(entry.type, std::uint32_t(0x4150504c)); // 'APPL'
        UPDRAFT_COMPARE(entry.dataSize, std::uint32_t(14036));
        REQUIRE(ticks >= 4); // reading and writing of both forks
    }

    void everyWayOfPacking()
    {
        const std::string plain = SitSamples::plain();
        for (const SitSamples::Packed& p : SitSamples::kPacked)
        {
            MemorySink sink;
            const std::string archive = SitBuilder().file("x", p.method, SitSamples::bytes(p.base64), plain).done();
            const std::string why = unpack(archive, sink);
            const std::string said = p.name + (": " + why);

            REQUIRE_MESSAGE(why.empty(), said);
            REQUIRE_MESSAGE(sink.forks["x"] == plain, p.name);
        }
    }

    // Each of the format's own tables has to be a code without gaps; a digit copied wrongly would almost always break
    // that.
    void tablesAreComplete()
    {
        using T = legacy::stuffit::Method13Tables;

        const auto full = [](const std::uint8_t* lengths, int count)
        {
            std::uint32_t sum = 0;

            for (int i = 0; i < count; ++i)
            {
                sum += lengths[i] ? 1u << (20 - lengths[i]) : 0;
            }

            return sum == 1u << 20;
        };

        for (int set = 0; set < T::kSets; ++set)
        {
            REQUIRE(full(T::kFirst[set], T::kSymbols));
            REQUIRE(full(T::kSecond[set], T::kSymbols));
            REQUIRE(full(T::kDistance[set], T::kDistances[set]));
        }

        REQUIRE(full(T::kMetaLengths, T::kMeta));
    }

    void foldersAndForks()
    {
        MemorySink sink;
        const std::string archive = SitBuilder()
                                        .folder("Demo 2.0")
                                        .file("Demo", 0, "data", "data", "resources")
                                        .folder("Extras")
                                        .end()
                                        .file("Empty", "")
                                        .file("Icon\r", "i")
                                        .end()
                                        .done("ST65");

        UPDRAFT_COMPARE(unpack(archive, sink), std::string());
        UPDRAFT_COMPARE(sink.ended, (std::vector<std::string>{ "Demo 2.0:Demo", "Demo 2.0:Empty", "Demo 2.0:Icon\r" }));
        UPDRAFT_COMPARE(sink.entries.size(), std::size_t(5));
        REQUIRE(sink.entries["Demo 2.0:Extras"].folder);
        UPDRAFT_COMPARE(sink.forks["Demo 2.0:Demo/rsrc"], std::string("resources"));
        REQUIRE(!sink.forks.count("Demo 2.0:Empty"));

        const StuffIt::Entry& entry = sink.entries["Demo 2.0:Demo"];

        UPDRAFT_COMPARE(int(entry.finderFlags), 0x2000);
        UPDRAFT_COMPARE(entry.modified, std::uint32_t(3000000000u));
    }

    static StuffItWriter::Fork forkOf(const std::string& bytes)
    {
        const auto read = [bytes](const StuffItWriter::Sink& sink)
        {
            return sink(bytes.substr(0, 2)) && sink(bytes.substr(2)) ? std::string() : std::string("stopped");
        };

        return { std::uint32_t(bytes.size()), read };
    }

    static StuffItWriter::Item file(const std::string& name, const std::string& data)
    {
        StuffItWriter::Item item;
        item.name = name;
        item.data = forkOf(data);

        return item;
    }

    static std::string written(const std::vector<StuffItWriter::Item>& items, std::string* archive)
    {
        const auto keep = [archive](std::string_view part)
        {
            archive->append(part);
            return true;
        };

        return StuffItWriter(keep).write(items);
    }

    void whatIsWrittenUnpacks()
    {
        StuffItWriter::Item program = file("Gr\xc3\xb6\xc3\x9f"
                                           "e",
                                           "data");
        program.type = 0x4150504c;
        program.creator = 0x55705473;
        program.finderFlags = 0x2000;
        program.resource = forkOf("resources");

        StuffItWriter::Item folder;
        folder.name = "Demo 2.0";
        folder.folder = true;
        folder.items = { program, file("Empty", "") };

        std::string archive;
        MemorySink sink;

        UPDRAFT_COMPARE(written({ folder }, &archive), std::string());
        UPDRAFT_COMPARE(unpack(archive, sink), std::string());

        const std::string path = "Demo 2.0:Gr\x9a\xa7"
                                 "e"; // MacRoman

        REQUIRE((sink.entries.count(path) == 1 && sink.entries.count("Demo 2.0:Empty") == 1));
        UPDRAFT_COMPARE(sink.forks[path] + "|" + sink.forks[path + "/rsrc"], std::string("data|resources"));
        UPDRAFT_COMPARE(sink.entries[path].type, std::uint32_t(0x4150504c));
        UPDRAFT_COMPARE(int(sink.entries[path].finderFlags), 0x2000);
    }

    void whatAnOldMacCannotNameIsNotWritten()
    {
        std::string archive;

        REQUIRE(contains(written({ file(std::string(32, 'x'), "a") }, &archive), "31 characters"));
        REQUIRE(contains(written({ file("\xe6\x97\xa5", "a") }, &archive), "doesn't know"));
        REQUIRE(contains(written({ file("a", "xx"), file("A", "xx") }, &archive), "two names"));

        StuffItWriter::Item grown = file("a", "abcdef");
        grown.data.size = 4;

        REQUIRE(contains(written({ grown }, &archive), "changed"));
    }

    void refusesWithAReason()
    {
        const std::string good = SitBuilder().file("x", "bytes").done();

        REQUIRE(refused(good).empty());

        for (const char* what : { "", "SIT!", "StuffIt", "PK\3\4 a zip file, which is something else entirely" })
        {
            UPDRAFT_COMPARE(refused(what), std::string("Not a StuffIt archive"));
        }

        REQUIRE(contains(refused("StuffIt!" + std::string(200, 'x')), ".sitx"));
        REQUIRE(contains(refused(SitBuilder().file("x", 16 + 15, "bytes", "bytes").done()), "password"));
        REQUIRE(contains(refused(SitBuilder().file("x", 14, "bytes", "bytes").done()), "not supported (14): x"));

        for (const std::string& name :
        {
            std::string(), std::string("."), std::string(".."), std::string("a:b"), std::string("a\0b", 3),
            std::string("a\nb"), std::string(64, 'n')
        })
        {
            REQUIRE_MESSAGE(!refused(SitBuilder().file(name, "bytes").done()).empty(), name);
        }

        REQUIRE(contains(refused(SitBuilder().end().done()), "damaged"));       // more ends than folders
        REQUIRE(contains(refused(SitBuilder().folder("a").done()), "damaged")); // and fewer

        SitBuilder deep;

        for (int i = 0; i < 33; ++i)
        {
            deep.folder("d");
        }

        REQUIRE(contains(refused(deep.done()), "too deep"));
        REQUIRE(contains(refused(SitBuilder().file("x", 0, "bytes", "other").done()), "damaged: x")); // the checksum
        REQUIRE(contains(refused(SitBuilder().file("x", 0, "byte", "bytes").done()), "damaged: x"));  // and the size
    }

    void limits()
    {
        const std::string archive = SitBuilder().file("a", "12345").file("b", "12345").done();
        StuffIt::Limits currentLimits;
        currentLimits.entries = 1;

        REQUIRE(contains(refused(archive, currentLimits), "too many"));
        currentLimits.entries = 2;
        currentLimits.bytes = 9;
        REQUIRE(contains(refused(archive, currentLimits), "too large"));
        currentLimits.bytes = 10;
        REQUIRE(refused(archive, currentLimits).empty());

        MemorySink sink;
        sink.room = 7;

        REQUIRE(contains(unpack(archive, sink), "Cannot write b"));
        UPDRAFT_COMPARE(sink.ended, std::vector<std::string>{ "a" });
        sink.refuse = "Not here";
        UPDRAFT_COMPARE(unpack(archive, sink), std::string("Not here"));
    }

    void cutOffAnywhere()
    {
        for (const std::string& whole :
             {
                 SitSamples::bytes(SitSamples::kDemo),
                 SitBuilder()
                     .folder("f")
                     .file("x", 13, SitSamples::bytes(SitSamples::kPacked[3].base64), SitSamples::plain())
                     .end()
                     .done()
             })
        {
            for (std::size_t n = 0; n < whole.size(); n += n < 200 ? 1 : 97)
            {
                REQUIRE_MESSAGE(!refused(whole.substr(0, n)).empty(), n);
            }
        }
    }

    void whatIsInstalled()
    {
        using P = legacy::Payload;
        using K = P::Kind;

        const auto pick = [](std::vector<P::Item> items)
        {
            std::string why;
            const P::Item* item = P::pick(items, &why);

            return item ? item->name : "- " + why;
        };

        UPDRAFT_COMPARE(pick({ { "Read Me", K::Other }, { "Demo", K::Application }, { "Goodies", K::Folder } }),
                        std::string("Demo"));
        UPDRAFT_COMPARE(pick({ { "Remove Demo", K::Application }, { "Demo.pkg", K::Package } }),
                        std::string("Demo.pkg"));
        UPDRAFT_COMPARE(pick({ { "Read Me", K::Other }, { "Demo 2.0", K::Folder } }), std::string("Demo 2.0"));
        REQUIRE(contains(pick({ { "A", K::Application }, { "B", K::Application }, { "C", K::Folder } }),
                         "more than one application"));
        REQUIRE(contains(pick({ { "A", K::Folder }, { "B", K::Folder } }), "more than one folder"));
        REQUIRE(contains(pick({ { "A", K::Package }, { "B", K::Package }, { "C", K::Application } }),
                         "more than one package"));
        REQUIRE(contains(pick({ { "Read Me", K::Other } }), "no application"));
        REQUIRE(contains(pick({}), "no application"));
    }
};

UPDRAFT_CASE(TstStuffIt, oneMadeByDropStuff)
UPDRAFT_CASE(TstStuffIt, everyWayOfPacking)
UPDRAFT_CASE(TstStuffIt, tablesAreComplete)
UPDRAFT_CASE(TstStuffIt, foldersAndForks)
UPDRAFT_CASE(TstStuffIt, whatIsWrittenUnpacks)
UPDRAFT_CASE(TstStuffIt, whatAnOldMacCannotNameIsNotWritten)
UPDRAFT_CASE(TstStuffIt, refusesWithAReason)
UPDRAFT_CASE(TstStuffIt, limits)
UPDRAFT_CASE(TstStuffIt, cutOffAnywhere)
UPDRAFT_CASE(TstStuffIt, whatIsInstalled)
