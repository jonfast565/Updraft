// +--------------------------------------------------------------------------------------------------+
// | File:        CorpusSupport.h                                                                     |
// | Description: Reads the packed collection of install scripts that the script language has to      |
// |              compile the same as before.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Corpus.h"
#include "support/File.h"
#include "support/TextOps.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/package/ZstdDecompressor.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <map>
#include <string>
#include <vector>

// The recorded uds compile corpus (tests/uds/corpus.jsonl.zst) and how to rebuild a record's folders, shared by the
// compiler replay (tst_uds_corpus) and the runtime trace oracle (tst_uds_runtrace).

namespace updraft::test::corpus
{

inline const std::string kCorpus = std::string(UDS_CORPUS_FILE);
// Scripts of the corpus with something changed at random, and short ones aimed at text, path and wildcard rules.
inline const std::string kAltered = kCorpus.substr(0, kCorpus.rfind('/')) + "/altered.jsonl.zst";

inline bool readCorpus(Corpus* c, std::string* why, const std::string& file = kCorpus)
{
    ::updraft::test::File f(file);

    if (!f.open(::updraft::test::File::ReadOnly))
    {
        *why = "cannot read " + file;

        return false;
    }

    const std::string packed = f.readAll();
    std::string text;

    pkg::ZstdDecompressor decompressor;

    const auto append = [&](std::string_view d)
    {
        text.append(d);
        return true;
    };

    if (const auto feed = decompressor.feed(std::string_view(packed.c_str(), std::size_t(packed.size())), append);
        feed || !decompressor.finished())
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

} // namespace updraft::test::corpus
