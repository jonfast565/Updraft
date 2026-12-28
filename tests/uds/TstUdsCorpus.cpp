// Replays every compile a full test run made (recorded with -DUPDRAFT_UDS_CORPUS_RECORD=ON, see
// libs/uds_lang/src/CorpusRecorder.h) and requires the same program and diagnostics, with folder paths normalised.
// To refresh: record into DIR with UPDRAFT_UDS_CORPUS=DIR ctest -E 'native|tst_uds_corpus', then run this suite with
// UPDRAFT_UDS_CORPUS_PACK=DIR.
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

        std::string text;

        for (const auto& [h, data] : blobs)
        {
            text += Json().set("blob", h).set("data", base::Crypto::toBase64(data)).dump() + "\n";
        }

        for (const Json& r : records)
        {
            text += Json().set("record", r).dump() + "\n";
        }

        REQUIRE(base::Fs::writeFileAtomic(kCorpus, pkg::ZstdCompressor::compress(text, 19),
                                          base::Fs::Access::KeepOrShared));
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
};

UPDRAFT_CASE(TstUdsCorpus, pack)
UPDRAFT_CASE(TstUdsCorpus, replaysEveryRecordedCompile)
