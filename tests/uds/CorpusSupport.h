#pragma once
// The recorded uds compile corpus (tests/uds/corpus.jsonl.zst) and how to rebuild a record's folders, shared by the
// compiler replay (tst_uds_corpus) and the runtime trace oracle (tst_uds_runtrace).
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/package/Zstd.h"
#include "updraft/uds/Compiler.h"

#include <algorithm>
#include <map>
#include <vector>
#include "Files.h"
#include "TextOps.h"
#include "updraft/base/Text.h"
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>

namespace updraft::test::corpus
{

using base::Json;

inline const std::string kCorpus = std::string(UDS_CORPUS_FILE);

// The records and the file contents they refer to.
struct Corpus
{
    std::map<std::string, std::string> blobs;
    std::vector<Json> records;
};

inline bool readCorpus(Corpus* c, std::string* why)
{
    ::updraft::test::File f(kCorpus);

    if (!f.open(::updraft::test::File::ReadOnly))
    {
        *why = "cannot read " + kCorpus;
        return false;
    }

    const std::string packed = f.readAll();
    std::string text;

    pkg::ZstdDecompressor z;
    if (const auto e = z.feed(std::string_view(packed.c_str(), std::size_t(packed.size())),
                              [&](std::string_view d)
                              {
                                  text.append(d);
                                  return true;
                              });
        e || !z.finished())
    {
        *why = "corrupt corpus";
        return false;
    }

    base::Json::ParseOptions po;
    po.maxDepth = 1000; // programs nest deeply

    std::size_t at = 0;
    while (at < text.size())
    {
        const std::size_t nl = text.find('\n', at);
        const auto line = base::Json::parse(std::string_view(text).substr(at, nl - at), nullptr, po);
        at = nl == std::string::npos ? text.size() : nl + 1;

        if (!line)
        {
            *why = "bad corpus line";
            return false;
        }

        if ((*line).contains("blob"))
        {
            c->blobs[(*line)["blob"].asString()] = *base::Crypto::fromBase64Up((*line)["data"].asString(), 64 << 20);
        }
        else
        {
            c->records.push_back((*line)["record"]);
        }
    }

    return true;
}

// Folder trees written once per distinct content.
class Trees
{
public:
    explicit Trees(const Corpus& c)
        : m_corpus(c)
    {}

    // A folder holding `tree`, or a path that does not exist when the original folder did not.
    std::string make(const Json& tree, bool existed)
    {
        if (!existed)
        {
            return m_tmp.filePath(std::string("missing"));
        }

        const std::string key = tree.dump();

        if (const auto it = m_made.find(key); it != m_made.end())
        {
            return it->second;
        }

        const std::string dir = m_tmp.filePath(std::to_string(m_made.size()));
        ::updraft::test::Dir().mkpath(dir);

        for (const Json& e : tree.array())
        {
            const std::string path = dir + '/' + e["path"].asString();

            if (e["dir"].asBool())
            {
                ::updraft::test::Dir().mkpath(path);
                continue;
            }

            ::updraft::test::Dir().mkpath(::updraft::test::FileInfo(path).path());

            if (e.contains("link"))
            {
                ::updraft::test::File::link(linkTarget(e), path);
                continue;
            }

            ::updraft::test::File f(path);

            const std::string& data = m_corpus.blobs.at(e["blob"].asString());
            if (f.open(::updraft::test::File::WriteOnly))
            {
                f.write(data.data(), std::int64_t(data.size()));
            }

            f.close();

            if (e["exec"].asBool())
            {
                f.setPermissions(f.permissions() | ::updraft::test::File::ExeOwner | ::updraft::test::File::ExeGroup |
                                 ::updraft::test::File::ExeOther);
            }
        }

        return m_made[key] = dir;
    }

private:
    // The recorded target, or a stand-in of the same kind when it is not there any more.
    std::string linkTarget(const Json& e)
    {
        const std::string target = e["link"].asString();
        if (::updraft::test::FileInfo(target).isAbsolute() && ::updraft::test::FileInfo::exists(target))
        {
            return target;
        }

        const std::string standIn =
            m_tmp.filePath(::updraft::base::Text::qtArg(std::string("link-target-%1"), std::to_string(m_standIns++)));

        if (e["linkToDir"].asBool())
        {
            ::updraft::test::Dir().mkpath(standIn);
        }
        else
        {
            ::updraft::test::File f(standIn);
            (void)f.open(::updraft::test::File::WriteOnly);
        } // a missing stand-in shows up as a mismatch

        return standIn;
    }

    const Corpus& m_corpus;
    int m_standIns = 0;
    ::updraft::test::TempDir m_tmp;
    std::map<std::string, std::string> m_made;
};

// Prefix rewriting, longest first, so a payload inside the include root maps to the payload.
class Paths
{
public:
    void add(const std::string& from, const std::string& to)
    {
        if (!from.empty())
        {
            m_map.emplace_back(from, to);
        }

        std::sort(m_map.begin(), m_map.end(),
                  [](const auto& a, const auto& b)
                  {
                      return a.first.size() > b.first.size();
                  });
    }

    std::string apply(std::string s) const
    {
        for (const auto& [from, to] : m_map)
        {
            s = ::updraft::base::Text::replaceAll(s, from, to);
        }

        return s;
    }

private:
    std::vector<std::pair<std::string, std::string>> m_map;
};

inline std::string firstDifference(const std::string& a, const std::string& b)
{
    std::ptrdiff_t i = 0;

    while (i < std::ssize(a) && i < std::ssize(b) && a[i] == b[i])
    {
        ++i;
    }

    const std::ptrdiff_t from = std::max<std::ptrdiff_t>(0, i - 80);
    return ::updraft::test::TextOps::mid(a, from, 200) + "\n vs\n " + ::updraft::test::TextOps::mid(b, from, 200);
}

inline std::string q(const Json& j, const char* key)
{
    return j[key].asString();
}

// One record's compile: its options with the folders rebuilt here, and how to name those folders back.
struct Replay
{
    uds::CompileOptions options;
    std::string name, source;
    Paths newToToken;

    static Replay prepare(const Json& r, Trees& trees, const Corpus& c)
    {
        Replay p;
        const bool custom = r["customReader"].asBool();
        // a custom reader never touches the disk: its include root only has to look like a path
        const std::string inc = custom ? std::string("/corpus/inc")
                                       : trees.make(r["includeTree"], !r["includeRootCanonical"].asString().empty());
        const std::string pay = trees.make(r["payloadTree"], !r["payloadDirCanonical"].asString().empty());
        Paths toNew;
        toNew.add(std::string("@INC@"), inc);
        toNew.add(std::string("@PAY@"), pay);

        for (const std::string& d : { inc, ::updraft::test::FileInfo(inc).canonicalFilePath() })
        {
            p.newToToken.add(d, "@INC@");
        }

        for (const std::string& d : { pay, ::updraft::test::FileInfo(pay).canonicalFilePath() })
        {
            p.newToToken.add(d, "@PAY@");
        }

        uds::CompileOptions& o = p.options;
        o.target = *uds::Target::parse(r["target"].asString());
        o.includeRoot = r["includeRoot"].asString().empty() ? std::string() : inc;
        o.payloadDir = r["payloadDir"].asString().empty() ? std::string() : pay;

        for (const auto& [k, v] : r["defines"].object())
        {
            o.defines[k] = toNew.apply(v.asString());
        }

        if (custom)
        {
            const Json reads = r["reads"];
            const Paths back = p.newToToken;
            o.readFile = [reads, &c, back](const std::string& path) -> std::optional<std::string>
            {
                const Json& v = reads[back.apply(path)];

                if (!v.isString())
                {
                    return std::nullopt;
                }

                return c.blobs.at(v.asString());
            };
        }

        p.name = toNew.apply(q(r, "name"));
        p.source = c.blobs.at(r["source"].asString());
        return p;
    }
};

} // namespace updraft::test::corpus
