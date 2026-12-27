// +--------------------------------------------------------------------------------------------------+
// | File:        QtCorpusSupport.h                                                                   |
// | Description: Reads the packed collection of install scripts with Qt, for the tests that compare  |
// |              the script language with its Qt twin.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Corpus.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/package/ZstdDecompressor.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QTemporaryDir>

#include <algorithm>

// The recorded uds compile corpus (tests/uds/corpus.jsonl.zst) and how to rebuild a record's folders, shared by the
// compiler replay (tst_uds_corpus) and the runtime trace oracle (tst_uds_runtrace).

namespace updraft::test::corpus
{

inline const QString kCorpus = QStringLiteral(UDS_CORPUS_FILE);

inline bool readCorpus(Corpus* c, QString* why)
{
    QFile file(kCorpus);

    if (!file.open(QIODevice::ReadOnly))
    {
        *why = "cannot read " + kCorpus;
        return false;
    }

    const QByteArray packed = file.readAll();
    std::string text;

    pkg::ZstdDecompressor decompressor;
    if (const auto feed = decompressor.feed(std::string_view(packed.constData(), std::size_t(packed.size())),
                                            [&](std::string_view d)
                                            {
                                                text.append(d);
                                                return true;
                                            });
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

inline QString firstDifference(const QString& a, const QString& b)
{
    qsizetype i = 0;

    while (i < a.size() && i < b.size() && a[i] == b[i])
    {
        ++i;
    }

    const qsizetype from = std::max<qsizetype>(0, i - 80);
    return a.mid(from, 200) + "\n vs\n " + b.mid(from, 200);
}

} // namespace updraft::test::corpus
