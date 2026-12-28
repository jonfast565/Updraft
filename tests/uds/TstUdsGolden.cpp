#include "support/Env.h"
#include "support/File.h"
#include "support/JsonOps.h"
#include "support/Random.h"
#include "support/Rows.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/TextOps.h"
#include "updraft/base/Text.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Target.h"

#include <array>
#include <cstdint>
#include <iterator>
#include <regex>
#include <string>

using namespace updraft::uds;
using updraft::test::readAll;

namespace
{

const std::string kData = std::string(UDS_TEST_DATA_DIR);

// Absolute paths and host-dependent file modes must not leak into goldens.
::updraft::base::Json normalize(const ::updraft::base::Json& v)
{
    if (v.isArray())
    {
        ::updraft::base::Json a = ::updraft::test::JsonOps::array();

        for (const auto& x : v)
        {
            a.push(normalize(x));
        }

        return a;
    }

    if (v.isObject())
    {
        ::updraft::base::Json o = ::updraft::test::JsonOps::object();

        const ::updraft::base::Json in = v;
        for (auto it = in.object().begin(); it != in.object().end(); ++it)
        {
            if (it->first == "mode")
            {
                continue;
            }

            o.set(it->first, normalize(it->second));
        }

        return o;
    }

    return v;
}

std::string baseName(std::string s)
{
    return ::updraft::base::Text::replaceAll(s, kData + '/', std::string());
}

void checkGolden(const std::string& name, const std::string& actual)
{
    const std::string path = kData + "/golden/" + name;

    if (::updraft::test::Env::isSet("UPDATE_GOLDENS"))
    {
        ::updraft::test::File f(path);

        REQUIRE(f.open(::updraft::test::File::WriteOnly | ::updraft::test::File::Truncate));
        f.write(actual);
        return;
    }

    const std::string expected = readAll(path);

    REQUIRE_MESSAGE(!expected.empty(), ("missing golden " + path + " (run with UPDATE_GOLDENS=1)").c_str());
    UPDRAFT_COMPARE(std::string(actual), std::string(expected));
}

}

class TstUdsGolden
{
public:
    void basicScriptCompilesForEveryTarget_data()
    {
        ::updraft::test::Rows::column("target");

        for (const char* t : { "windows-x64", "macos-arm64", "linux-x64" })
        {
            ::updraft::test::Rows::newRow(t) << static_cast<std::string>(std::string(t));
        }
    }

    void basicScriptCompilesForEveryTarget()
    {
        UPDRAFT_FETCH(std::string, target);

        CompileOptions options;
        options.target = *Target::parse(target);
        options.payloadDir = kData + "/golden/payload";
        const auto compiled = compileFile(kData + "/golden/basic.uds", options);
        std::string msgs;

        for (const auto& d : compiled.diagnostics)
        {
            msgs += d.toString() + '\n';
        }

        REQUIRE_MESSAGE(compiled.ok(), (msgs).c_str());

        ::updraft::base::Json j = compiled.program->toJson();
        ::updraft::base::Json src = ::updraft::test::JsonOps::array();

        for (const auto& s : j["sources"])
        {
            src.push(baseName(s.asString()));
        }

        j.set("sources", src);

        const std::string text = ::updraft::base::Json(normalize(j)).dumpPretty();

        checkGolden("basic." + target + ".json", text);
    }

    void errorScript()
    {
        CompileOptions options;
        options.target = *Target::parse("linux-x64");
        const auto compiled = compileFile(kData + "/golden/errors.uds", options);

        REQUIRE(!compiled.ok());

        std::string text;

        for (const auto& d : compiled.diagnostics)
        {
            text += baseName(d.toString()) + '\n';
        }

        checkGolden("errors.linux-x64.err", text);
    }

    void compilingIsDeterministic()
    {
        CompileOptions options;
        options.target = *Target::parse("macos-arm64");
        options.payloadDir = kData + "/golden/payload";
        const auto compiled = compileFile(kData + "/golden/basic.uds", options);
        const auto otherCompiled = compileFile(kData + "/golden/basic.uds", options);

        UPDRAFT_COMPARE(compiled.program->dump(), otherCompiled.program->dump());
    }

    // Truncated and corrupted input must yield diagnostics, never a crash or a hang.
    void truncatedInputNeverCrashes()
    {
        const std::string src = readAll(kData + "/golden/basic.uds") + readAll(kData + "/golden/errors.uds");
        CompileOptions options;
        for (int cut = 0; cut <= std::ssize(src); ++cut)
        {
            const auto compiled = compileSource("fuzz.uds", src.substr(0, cut), options);

            REQUIRE_MESSAGE((compiled.ok() || !compiled.diagnostics.empty()),
                            (::updraft::base::Text::qtArg(std::string("cut %1"), std::to_string(cut))).c_str());
        }
    }

    void mutatedInputNeverCrashes()
    {
        const std::string base = readAll(kData + "/golden/basic.uds");
        ::updraft::test::Random rng(1234);
        CompileOptions options;
        for (int iter = 0; iter < 1500; ++iter)
        {
            std::string text = base;

            const int edits = 1 + int(rng.bounded(6u));
            for (int e = 0; e < edits && !text.empty(); ++e)
            {
                const int pos = int(rng.bounded(std::uint32_t(text.size())));
                switch (rng.bounded(4u))
                {
                case 0:
                    text[pos] = char(rng.bounded(256u));
                    break;
                case 1:
                    text.insert(pos, 1, char(rng.bounded(256u)));
                    break;
                case 2:
                    text.erase(pos, 1 + int(rng.bounded(8u)));
                    break;
                default:
                    text.insert(pos, ::updraft::test::TextOps::mid(std::string("\"$\\${!;/*\n"), int(rng.bounded(10u)),
                                                                   1 + int(rng.bounded(3u))));
                    break;
                }
            }

            const auto compiled = compileSource("fuzz.uds", text, options);

            REQUIRE_MESSAGE((compiled.ok() || !compiled.diagnostics.empty()),
                            (::updraft::base::Text::qtArg(std::string("iteration %1"), std::to_string(iter))).c_str());
        }
    }

    void randomBinaryNeverCrashes()
    {
        ::updraft::test::Random rng(99);
        CompileOptions options;
        for (int iter = 0; iter < 300; ++iter)
        {
            std::string text(int(rng.bounded(400u)), '\0');

            for (char& c : text)
            {
                c = char(rng.bounded(256u));
            }

            (void)compileSource("bin.uds", text, options);
        }
    }

    void hostileSizes()
    {
        CompileOptions options;

        // very long line
        REQUIRE(!compileSource("x.uds", "Name \"" + std::string(100000, 'a') + "\"\n", options).ok());

        // deep nesting of blocks
        std::string deep = "Function f\n";

        for (int i = 0; i < 200; ++i)
        {
            deep += "${If} $0 == 1\n";
        }

        REQUIRE(!compileSource("x.uds", deep, options).ok());

        // macro bomb: each level doubles
        std::string bomb = "!macro M0\nDetailPrint \"x\"\n!macroend\n";

        for (int i = 1; i < 30; ++i)
        {
            bomb += "!macro M" + std::to_string(i) + "\n!insertmacro M" + std::to_string(i - 1) + "\n!insertmacro M" +
                    std::to_string(i - 1) + "\n!macroend\n";
        }

        bomb += "Function f\n!insertmacro M29\nFunctionEnd\n";

        const auto compiled = compileSource("x.uds", bomb, options);

        REQUIRE(!compiled.ok()); // capped, not exponential time/memory
    }
};

UPDRAFT_DATA_CASE(TstUdsGolden, basicScriptCompilesForEveryTarget)
UPDRAFT_CASE(TstUdsGolden, errorScript)
UPDRAFT_CASE(TstUdsGolden, compilingIsDeterministic)
UPDRAFT_CASE(TstUdsGolden, truncatedInputNeverCrashes)
UPDRAFT_CASE(TstUdsGolden, mutatedInputNeverCrashes)
UPDRAFT_CASE(TstUdsGolden, randomBinaryNeverCrashes)
UPDRAFT_CASE(TstUdsGolden, hostileSizes)
