// Replays every compile a full test run made (recorded with -DUPDRAFT_UDS_CORPUS_RECORD=ON, see
// libs/uds_lang/src/CorpusRecorder.h) and requires the same program and diagnostics, with folder paths normalised.
// To refresh: record into DIR with UPDRAFT_UDS_CORPUS=DIR ctest -E 'native|tst_uds_corpus', then run this suite with
// UPDRAFT_UDS_CORPUS_PACK=DIR.
// altered.jsonl.zst has broken and tricky scripts with the answers the compiler gave on 2026-12-30, when they were
// still compared with those of its predecessor. After a change of the language on purpose: UPDRAFT_UDS_ALTERED_PACK=1.
#include "../fuzz/FuzzSupport.h"
#include "Corpus.h"
#include "CorpusSupport.h"
#include "Packer.h"
#include "Replay.h"
#include "support/Dir.h"
#include "support/Env.h"
#include "support/ListOps.h"
#include "support/Log.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "Trees.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/package/ZstdCompressor.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/CompileResult.h"

#include <map>
#include <string>
#include <vector>

using namespace updraft;
using base::Json;
using namespace updraft::test::corpus;

class TstUdsCorpus
{
public:
    void pack()
    {
        const std::string raw = ::updraft::test::Env::get("UPDRAFT_UDS_CORPUS_PACK");

        if (raw.empty())
        {
            UPDRAFT_SKIP("set UPDRAFT_UDS_CORPUS_PACK=DIR to rebuild the corpus from a recording");
        }

        std::vector<Json> records;
        std::map<std::string, std::string> blobs;
        base::Json::ParseOptions po;
        po.maxDepth = 1000;
        int dropped = 0;

        for (const std::string& n :
             ::updraft::test::Dir(raw).entryList({ "*.json" }, ::updraft::test::Dir::Files, ::updraft::test::Dir::Name))
        {
            const auto content = base::Fs::readFile((raw + '/' + n), 64 << 20);
            const auto parsed = content ? base::Json::parse(*content, nullptr, po) : std::nullopt;

            REQUIRE_MESSAGE(parsed, (n).c_str());

            const Json rec = Packer::tokenize(*parsed);
            std::map<std::string, std::string> mine;

            if (!Packer::blobsOf(rec, raw, &mine) || Packer::isPrivate(rec.dump()))
            {
                ++dropped;
                continue;
            }

            blobs.insert(mine.begin(), mine.end());
            records.push_back(rec);
        }

        write(kCorpus, blobs, records);
        ::updraft::test::Log::info("packed %zu records, %zu blobs; dropped %d that name a home or temp folder",
                                   records.size(), blobs.size(), dropped);
    }

    // A payload file's mode comes from the file itself, and Windows has no execute bit for a name like "bin/app": there
    // 493 (0755) is read as 420 (0644) on both sides.
    static std::string withoutExecBits(const std::string& program)
    {
#ifdef _WIN32
        return ::updraft::base::Text::replaceAll(program, "\"mode\":493", "\"mode\":420");
#else
        return program;
#endif
    }

    void replaysEveryRecordedCompile()
    {
        Corpus corpus;
        std::string why;

        REQUIRE_MESSAGE(readCorpus(&corpus, &why), (why).c_str());
        REQUIRE(corpus.records.size() > 1000);

        Trees trees(corpus);
        int failures = 0;

        int sinceThen = 0;
        for (const Json& r : corpus.records)
        {
            const Replay replay = Replay::prepare(r, trees, corpus);
            const uds::CompileResult got = uds::compileSource(replay.name, replay.source, replay.options);
            std::vector<std::string> want;
            std::vector<std::string> have;

            for (const Json& d : r["diagnostics"].array())
            {
                ::updraft::test::ListOps::append(want, { d.asString() });
            }

            for (const auto& d : got.diagnostics)
            {
                ::updraft::test::ListOps::append(have, { replay.newToToken.apply(d.toString()) });
            }

            const std::string wantProg = withoutExecBits(r["program"].isString() ? q(r, "program") : std::string());
            const std::string haveProg =
                withoutExecBits(got.program ? replay.newToToken.apply(got.program->dump()) : std::string());

            if (want == have && wantProg == haveProg)
            {
                continue;
            }

            // recorded when memory was not something to require yet
            if (want.size() == 1 && ::updraft::base::Text::contains(want.front(), "unknown kind 'memory'") &&
                got.ok() && ++sinceThen == 1)
            {
                continue;
            }

            if (++failures <= 5)
            {
                ::updraft::test::Log::warning().noquote()
                    << "MISMATCH" << q(r, "name") << "\n want:" << ::updraft::base::Text::join(want, " | ")
                    << "\n have:" << ::updraft::base::Text::join(have, " | ")
                    << (wantProg == haveProg ? std::string()
                                             : "\n program differs at:\n " + firstDifference(wantProg, haveProg));
            }
        }

        UPDRAFT_COMPARE(failures, 0);
    }

    // Scripts the way authors and attackers get them wrong: each still gets the same messages, or the same program.
    void alteredScriptsGetTheSameAnswers()
    {
        Corpus corpus;
        std::string why;

        REQUIRE_MESSAGE(readCorpus(&corpus, &why, kAltered), why.c_str());
        REQUIRE(corpus.records.size() > 4000);

        const bool packing = !::updraft::test::Env::get("UPDRAFT_UDS_ALTERED_PACK").empty();
        Trees trees(corpus);
        int failures = 0;

        for (Json& r : corpus.records)
        {
#ifdef _WIN32
            if (r["unix"].asBool())
            {
                continue; // names, links and modes in its payload that Windows does not have
            }
#endif

#ifndef __APPLE__
            if (r["mac"].asBool())
            {
                continue; // a letter and its accent apart in a file's name: a Mac's disk joins them, others keep them
            }
#endif

            const Replay replay = Replay::prepare(r, trees, corpus);

            if (windowsReadsItsPath(replay.source))
            {
                continue; // installersOnWindows()
            }

            const uds::CompileResult got = uds::compileSource(replay.name, replay.source, replay.options);
            Json said = Json::Array();

            for (const auto& d : got.diagnostics)
            {
                said.push(replay.newToToken.apply(d.toString()));
            }

            const Json program = got.program ? Json(replay.newToToken.apply(got.program->dump())) : Json();

            if (said == r["diagnostics"] && program == r["program"])
            {
                continue;
            }

            if (++failures <= 5 && !packing)
            {
                ::updraft::test::Log::warning().noquote()
                    << "MISMATCH\n source:" << replay.source.substr(0, 2000) << "\n want:" << r["diagnostics"].dump()
                    << "\n have:" << said.dump()
                    << "\n program:" << firstDifference(r["program"].asString(), program.asString());
            }

            r.set("diagnostics", said).set("program", program);
        }

        if (packing)
        {
            write(kAltered, corpus.blobs, corpus.records);
            UPDRAFT_SKIP((std::to_string(failures) + " answers changed").c_str());
        }

        UPDRAFT_COMPARE(failures, 0);
    }

    // A drive and a backslash are part of a name on a Mac and on Linux; the answers were recorded there.
    void installersOnWindows()
    {
#ifdef _WIN32
        for (const char* outside : { "c:/x", "\u00e9:x", "..\\x" })
        {
            const uds::CompileResult got = withInstaller(outside);

            REQUIRE_MESSAGE(got.diagnostics.size() == 1, outside);
            REQUIRE(::updraft::base::Text::contains(got.diagnostics.front().toString(),
                                                    "/installer must be a file in the payload"));
        }

        const uds::CompileResult got = withInstaller("sub\\c.txt");

        REQUIRE(got.program);
        REQUIRE(::updraft::base::Text::contains(got.program->dump(), "\"installer\":\"sub/c.txt\""));
#else
        UPDRAFT_SKIP("only Windows reads these paths in its own way");
#endif
    }

private:
    static uds::CompileResult withInstaller(const std::string& path)
    {
        return uds::compileSource(
            "trap.uds", "Product \"p\"\nVersion \"1.0.0\"\nRequires runtime dotnet /installer \"" + path + "\"\n", {});
    }

    static bool windowsReadsItsPath([[maybe_unused]] const std::string& source)
    {
#ifdef _WIN32
        static const std::string kFlag = "/installer \"";
        const std::size_t at = source.find(kFlag);

        if (at == std::string::npos)
        {
            return false;
        }

        const std::size_t from = at + kFlag.size();
        const std::string path = source.substr(from, source.find('"', from) - from);
        const std::u16string wide = ::updraft::base::Text::toUtf16(path);

        return path.find('\\') != std::string::npos || (wide.size() > 1 && wide[1] == u':');
#else
        return false;
#endif
    }

    static void write(const std::string& file, const std::map<std::string, std::string>& blobs,
                      const std::vector<Json>& records)
    {
        std::string text;

        for (const auto& [h, data] : blobs)
        {
            text += Json().set("blob", h).set("data", base::Crypto::toBase64(data)).dump() + "\n";
        }

        for (const Json& r : records)
        {
            text += Json().set("record", r).dump() + "\n";
        }

        REQUIRE(
            base::Fs::writeFileAtomic(file, pkg::ZstdCompressor::compress(text, 19), base::Fs::Access::KeepOrShared));
    }
};

UPDRAFT_CASE(TstUdsCorpus, pack)
UPDRAFT_CASE(TstUdsCorpus, replaysEveryRecordedCompile)
UPDRAFT_CASE(TstUdsCorpus, alteredScriptsGetTheSameAnswers)
UPDRAFT_CASE(TstUdsCorpus, installersOnWindows)
