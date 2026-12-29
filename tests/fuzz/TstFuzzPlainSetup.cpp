// Deterministic mutation fuzzing of what a plain setup program carries. It runs as administrator: whatever a damaged or
// made-up file says, no path leads out of the folder, and nothing crashes.
#include "../installers/BenchSource.h"
#include "FuzzSupport.h"
#include "support/Test.h"
#include "updraft/base/Sha256.h"
#include "updraft/plain_setup/SetupPayload.h"

#include <cerrno>

using namespace updraft;

class TstFuzzPlainSetup
{
public:
    static plain::SetupList sample()
    {
        plain::SetupList list;
        list.id = "acme-notes";
        list.name = "Acme Notes";
        list.version = "1.2.0";
        list.publisher = "Acme";
        list.system = "windows-x64";
        list.folder = "<PROGRAMFILES>\\Acme Notes";
        list.offer = plain::SetupList::Offer::Menu;
        list.starts = "bin/notes.exe";

        list.files =
        {
            {
                "bin",
                0,
                true
            },
            {
                "bin/notes.exe",
                12,
                false
            },
            {
                "read me.txt",
                3,
                false
            }
        };

        return list;
    }

    static void inside(const plain::SetupList& list)
    {
        for (const auto& file : list.files)
        {
            REQUIRE(file.size >= 0);

            for (const std::string& part : base::Text::split(file.path, '/'))
            {
                REQUIRE((!part.empty() && part != "." && part != ".."));
                REQUIRE(part.find_first_of("\\:*?\"<>|") == std::string::npos);
            }
        }
    }

    void lists()
    {
        test::Random rng(0x71);
        const std::string good = sample().text();
        std::string why;

        REQUIRE(plain::SetupList::read(good, &why));

        for (int i = 0; i < kTextIters; ++i)
        {
            std::string bad = good;

            for (int n = 0; n < 3; ++n)
            {
                bad[std::size_t(rng.bounded(int(bad.size())))] = "/\\.:\"~{}[],0\n\xff"[rng.bounded(15)];
            }

            if (const auto list = plain::SetupList::read(bad, &why))
            {
                inside(*list);
            }
            else
            {
                REQUIRE_FALSE(why.empty());
            }
        }
    }

    void pathsThatLeadOut()
    {
        for (const char* path : { "../x", "a/../../x", "/x", "C:/x", "C:x", "a\\..\\x", "a//b", ".", "..", "a/.", "" })
        {
            plain::SetupList list = sample();
            std::string why;

            list.files.push_back({ path, 1, false });
            INFO(path);
            REQUIRE_FALSE(plain::SetupList::read(list.text(), &why));
        }
    }

    void programs()
    {
        test::Random rng(0x72);
        const std::string text = sample().text();
        const std::string contents(40, 'x');
        base::Sha256 hash;

        hash.add(text + contents);

        const std::string good = std::string("MZ") + std::string(300, '\0') + text + contents +
                                 plain::SetupPayload::tail(std::int64_t(text.size()), 40, hash.finish());
        std::string why;
        BenchSource whole(good);

        REQUIRE(plain::SetupPayload::find(whole, &why));

        for (int i = 0; i < kTextIters; ++i)
        {
            BenchSource bad(good);
            const std::size_t from = i % 2 ? 0 : good.size() - plain::SetupPayload::kTail;
            const std::size_t count = i % 2 ? 300 : plain::SetupPayload::kTail - 8;

            bad.bytes[from + std::size_t(rng.bounded(int(count)))] = char(rng.bounded(256));

            if (i % 7 == 0)
            {
                bad.bytes.resize(std::size_t(rng.bounded(int(bad.bytes.size()))));
            }

            if (const auto payload = plain::SetupPayload::find(bad, &why))
            {
                inside(payload->list());

                const auto goOn = [](std::int64_t, std::int64_t)
                {
                    return true;
                };

                const auto take = [](std::string_view)
                {
                    return std::string();
                };

                payload->check(bad, goOn);
                payload->unpack(bad, take);
            }
        }
    }
};

UPDRAFT_CASE(TstFuzzPlainSetup, lists)
UPDRAFT_CASE(TstFuzzPlainSetup, pathsThatLeadOut)
UPDRAFT_CASE(TstFuzzPlainSetup, programs)
