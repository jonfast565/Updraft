// Deterministic mutation fuzzing of what the packager reads out of files nobody checked: headers of programs, what a
// macOS package says about itself, and the names of files. Whatever they hold, it never crashes, and what it makes of a
// name can be used.
#include "../packager/ProgramSamples.h"
#include "FuzzSupport.h"
#include "support/Test.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Version.h"
#include "updraft/packager/FileName.h"
#include "updraft/packager/PackageFacts.h"
#include "updraft/packager/Program.h"

using namespace updraft;

class TstFuzzPackager
{
public:
    void programs()
    {
        test::Random rng(0x5e);

        std::vector<std::string> samples =
        {
            ProgramSamples::windows(0x8664, 2, { "Acme Notes", "2.1.0", "Acme" }),
            ProgramSamples::windows(0x14c, 3, { "", "", "" }), ProgramSamples::linux(62, true),
            ProgramSamples::linux(183, true, true)
        };

#ifdef __APPLE__
        samples.push_back(base::Fs::readPrefix("/bin/echo", 1 << 18).value_or(""));
#endif

        for (const std::string& good : samples)
        {
            REQUIRE(packager::Program::parse(good));

            for (int i = 0; i < kTextIters; ++i)
            {
                std::string bad = good;

                for (int n = 0; n < 4; ++n)
                {
                    bad[std::size_t(rng.bounded(int(std::min<std::size_t>(bad.size(), 2048))))] =
                        char(rng.bounded(256));
                }

                if (i % 5 == 0)
                {
                    bad.resize(std::size_t(rng.bounded(int(bad.size()))));
                }

                const auto program = packager::Program::parse(bad);
                if (program)
                {
                    REQUIRE((!program->os.empty() && !program->archs.empty()));
                }
            }
        }

        // one program for several processors that says it is itself inside
        std::string loop = std::string("\xca\xfe\xba\xbe\0\0\0\1", 8) + std::string(20, '\0');

        REQUIRE(!packager::Program::parse(loop));
    }

    void packageFacts()
    {
        const std::string distribution =
            "<?xml version=\"1.0\"?><installer-gui-script minSpecVersion=\"1\"><title>Acme Notes</title><product id=\"org.example\" version=\"2.1\"/>"
            "<pkg-ref id=\"org.example\" version=\"2.1.0\">#acme.pkg</pkg-ref></installer-gui-script>";
        const auto facts =
            packager::PackageFacts::parse(distribution, "<pkg-info identifier=\"org.example\" version=\"2.1.5\"/>");

        UPDRAFT_COMPARE(facts.name, std::string("Acme Notes"));
        UPDRAFT_COMPARE(facts.version, std::string("2.1.5"));
        UPDRAFT_COMPARE(packager::PackageFacts::parse(distribution, "").version, std::string("2.1"));

        test::Random rng(0x5f);
        for (int i = 0; i < kTextIters; ++i)
        {
            packager::PackageFacts::parse(mutate(rng, distribution), mutate(rng, "<pkg-info version=\"2.1.5\"/>"));
        }
    }

    void names()
    {
        test::Random rng(0x60);
        for (const std::string& good :
             {
                 std::string("Acme-Notes-2.1.0-x64.msi"), std::string("FCC_16_200_OSX_64bit.dmg"),
                 std::string("Zürich v3.0b1 (setup).tar.gz")
             })
        {
            for (int i = 0; i < kTextIters; ++i)
            {
                const std::string name = mutate(rng, good);
                const auto parts = packager::FileName::split(name);
                const auto version = packager::FileName::version(parts.version);

                REQUIRE((version.text.empty() || base::Version::parse(version.text)));

                const std::string id = packager::FileName::productId(name);
                const std::string plain = packager::FileName::plain(name);

                REQUIRE((id.empty() || packager::FileName::isProductId(id)));
                UPDRAFT_COMPARE(packager::FileName::plain(plain), plain);
                REQUIRE(plain.find_first_of("\"$/\\") == std::string::npos);
            }
        }
    }
};

UPDRAFT_CASE(TstFuzzPackager, programs)
UPDRAFT_CASE(TstFuzzPackager, packageFacts)
UPDRAFT_CASE(TstFuzzPackager, names)
