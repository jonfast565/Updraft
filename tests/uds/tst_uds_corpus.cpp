// Replays every compile a full test run made (recorded with -DUPDRAFT_UDS_CORPUS_RECORD=ON, see
// libs/uds_lang/src/CorpusRecorder.h) and requires the same program and diagnostics, with folder paths normalised.
// To refresh: record into DIR with UPDRAFT_UDS_CORPUS=DIR ctest -E 'native|tst_uds_corpus', then run this suite with UPDRAFT_UDS_CORPUS_PACK=DIR.
#include "../support/TestUtil.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/package/Zstd.h"
#include "updraft/uds/Compiler.h"
#include "CorpusSupport.h"
#include "../fuzz/FuzzSupport.h"

#include "Test.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include "ContainerOps.h"
#include "Files.h"
#include "Utility.h"
#include "updraft/base/Text.h"
#include <string>
#include <vector>

using namespace updraft;
using base::Json;
using namespace updraft::test::corpus;

namespace
{

// Turns a raw recording into a committed record: the folders become @INC@ / @PAY@ everywhere, and a record that still
// names this machine's home or temp folders (directly or in a file it uses) is left out.
class Packer
{
public:
    static Json tokenize(const Json& r)
    {
        std::vector<std::pair<std::string, std::string>> roots;

        for (const char* k : { "includeRoot", "includeRootCanonical" })
        {
            if (!r[k].asString().empty())
            {
                roots.emplace_back(r[k].asString(), "@INC@");
            }
        }

        for (const char* k : { "payloadDir", "payloadDirCanonical" })
        {
            if (!r[k].asString().empty())
            {
                roots.emplace_back(r[k].asString(), "@PAY@");
            }
        }

        std::sort(roots.begin(), roots.end(),
                  [](const auto& a, const auto& b)
                  {
                      return a.first.size() > b.first.size();
                  });
        return walk(r, roots);
    }

    static bool isPrivate(std::string_view text)
    {
        for (const char* p : { "/Users/", "/home/", "/var/folders/", "C:\\Users" })
        {
            if (text.find(p) != std::string_view::npos)
            {
                return true;
            }
        }

        return false;
    }

    // The files a record uses, read from the recording; false when one is missing or private.
    static bool blobsOf(const Json& r, const std::string& raw, std::map<std::string, std::string>* out)
    {
        std::vector<std::string> ids{ r["source"].asString() };

        for (const char* t : { "includeTree", "payloadTree" })
        {
            for (const Json& e : r[t].array())
            {
                if (e.contains("blob"))
                {
                    ids.push_back(e["blob"].asString());
                }
            }
        }

        for (const auto& [k, v] : r["reads"].object())
        {
            if (v.isString())
            {
                ids.push_back(v.asString());
            }
        }

        for (const std::string& id : ids)
        {
            const auto data = base::Fs::readFile(raw + "/blobs/" + id, 64 << 20);

            if (!data || isPrivate(*data))
            {
                return false;
            }

            (*out)[id] = *data;
        }

        return true;
    }

private:
    static std::string replaced(std::string s, const std::vector<std::pair<std::string, std::string>>& roots)
    {
        for (const auto& [from, to] : roots)
        {
            for (std::size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size()))
            {
                s.replace(at, from.size(), to);
            }
        }

        return s;
    }

    static Json walk(const Json& j, const std::vector<std::pair<std::string, std::string>>& roots)
    {
        if (j.isString())
        {
            return Json(replaced(j.asString(), roots));
        }

        if (j.isArray())
        {
            Json a = Json::Array();

            for (const Json& x : j.array())
            {
                a.push(walk(x, roots));
            }

            return a;
        }

        if (!j.isObject())
        {
            return j;
        }

        Json o = Json::Object();

        for (const auto& [k, v] : j.object())
        {
            o.set(replaced(k, roots), walk(v, roots));
        }

        return o;
    }
};

} // namespace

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
            const auto r = base::Fs::readFile((raw + '/' + n), 64 << 20);
            const auto j = r ? base::Json::parse(*r, nullptr, po) : std::nullopt;
            REQUIRE_MESSAGE(j, (n).c_str());
            const Json rec = Packer::tokenize(*j);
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
        Corpus c;
        std::string why;
        REQUIRE_MESSAGE(readCorpus(&c, &why), (why).c_str());
        REQUIRE(c.records.size() > 1000);
        Trees trees(c);
        int failures = 0, sinceThen = 0;

        for (const Json& r : c.records)
        {
            const Replay p = Replay::prepare(r, trees, c);
            const uds::CompileResult got = uds::compileSource(p.name, p.source, p.options);
            std::vector<std::string> want, have;

            for (const Json& d : r["diagnostics"].array())
            {
                ::updraft::test::ListOps::append(want, { d.asString() });
            }

            for (const auto& d : got.diagnostics)
            {
                ::updraft::test::ListOps::append(have, { p.newToToken.apply(d.toString()) });
            }

            const std::string wantProg = withoutExecBits(r["program"].isString() ? q(r, "program") : std::string());
            const std::string haveProg =
                withoutExecBits(got.program ? p.newToToken.apply(got.program->dump()) : std::string());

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
