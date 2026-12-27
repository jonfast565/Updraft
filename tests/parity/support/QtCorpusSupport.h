#pragma once
// The recorded uds compile corpus (tests/uds/corpus.jsonl.zst) and how to rebuild a record's folders, shared by the
// compiler replay (tst_uds_corpus) and the runtime trace oracle (tst_uds_runtrace).
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/package/Zstd.h"
#include "updraft/uds/Compiler.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <algorithm>
#include <map>
#include <vector>

namespace updraft::test::corpus
{

using base::Json;

inline const QString kCorpus = QStringLiteral(UDS_CORPUS_FILE);

// The records and the file contents they refer to.
struct Corpus
{
    std::map<std::string, std::string> blobs;
    std::vector<Json> records;
};

inline bool readCorpus(Corpus* c, QString* why)
{
    QFile f(kCorpus);

    if (!f.open(QIODevice::ReadOnly))
    {
        *why = "cannot read " + kCorpus;
        return false;
    }

    const QByteArray packed = f.readAll();
    std::string text;

    pkg::ZstdDecompressor z;
    if (const auto e = z.feed(std::string_view(packed.constData(), std::size_t(packed.size())),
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
    QString make(const Json& tree, bool existed)
    {
        if (!existed)
        {
            return m_tmp.filePath(QStringLiteral("missing"));
        }

        const std::string key = tree.dump();

        if (const auto it = m_made.find(key); it != m_made.end())
        {
            return it->second;
        }

        const QString dir = m_tmp.filePath(QString::number(m_made.size()));
        QDir().mkpath(dir);

        for (const Json& e : tree.array())
        {
            const QString path = dir + u'/' + QString::fromStdString(e["path"].asString());

            if (e["dir"].asBool())
            {
                QDir().mkpath(path);
                continue;
            }

            QDir().mkpath(QFileInfo(path).path());

            if (e.contains("link"))
            {
                QFile::link(linkTarget(e), path);
                continue;
            }

            QFile f(path);

            const std::string& data = m_corpus.blobs.at(e["blob"].asString());
            if (f.open(QIODevice::WriteOnly))
            {
                f.write(data.data(), qint64(data.size()));
            }

            f.close();

            if (e["exec"].asBool())
            {
                f.setPermissions(f.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeGroup |
                                 QFileDevice::ExeOther);
            }
        }

        return m_made[key] = dir;
    }

private:
    // The recorded target, or a stand-in of the same kind when it is not there any more.
    QString linkTarget(const Json& e)
    {
        const QString target = QString::fromStdString(e["link"].asString());
        if (QFileInfo(target).isAbsolute() && QFileInfo::exists(target))
        {
            return target;
        }

        const QString standIn = m_tmp.filePath(QStringLiteral("link-target-%1").arg(m_standIns++));

        if (e["linkToDir"].asBool())
        {
            QDir().mkpath(standIn);
        }
        else
        {
            QFile f(standIn);
            (void)f.open(QIODevice::WriteOnly);
        } // a missing stand-in shows up as a mismatch

        return standIn;
    }

    const Corpus& m_corpus;
    int m_standIns = 0;
    QTemporaryDir m_tmp;
    std::map<std::string, QString> m_made;
};

// Prefix rewriting, longest first, so a payload inside the include root maps to the payload.
class Paths
{
public:
    void add(const QString& from, const QString& to)
    {
        if (!from.isEmpty())
        {
            m_map.emplace_back(from, to);
        }

        std::sort(m_map.begin(), m_map.end(),
                  [](const auto& a, const auto& b)
                  {
                      return a.first.size() > b.first.size();
                  });
    }

    QString apply(QString s) const
    {
        for (const auto& [from, to] : m_map)
        {
            s.replace(from, to);
        }

        return s;
    }

private:
    std::vector<std::pair<QString, QString>> m_map;
};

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

inline QString q(const Json& j, const char* key)
{
    return QString::fromStdString(j[key].asString());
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
        const QString inc = custom ? QStringLiteral("/corpus/inc")
                                   : trees.make(r["includeTree"], !r["includeRootCanonical"].asString().empty());
        const QString pay = trees.make(r["payloadTree"], !r["payloadDirCanonical"].asString().empty());
        Paths toNew;
        toNew.add(QStringLiteral("@INC@"), inc);
        toNew.add(QStringLiteral("@PAY@"), pay);

        for (const QString& d : { inc, QFileInfo(inc).canonicalFilePath() })
        {
            p.newToToken.add(d, "@INC@");
        }

        for (const QString& d : { pay, QFileInfo(pay).canonicalFilePath() })
        {
            p.newToToken.add(d, "@PAY@");
        }

        uds::CompileOptions& o = p.options;
        o.target = *uds::Target::parse(r["target"].asString());
        o.includeRoot = r["includeRoot"].asString().empty() ? std::string() : inc.toStdString();
        o.payloadDir = r["payloadDir"].asString().empty() ? std::string() : pay.toStdString();

        for (const auto& [k, v] : r["defines"].object())
        {
            o.defines[k] = toNew.apply(QString::fromStdString(v.asString())).toStdString();
        }

        if (custom)
        {
            const Json reads = r["reads"];
            const Paths back = p.newToToken;
            o.readFile = [reads, &c, back](const std::string& path) -> std::optional<std::string>
            {
                const Json& v = reads[back.apply(QString::fromStdString(path)).toStdString()];

                if (!v.isString())
                {
                    return std::nullopt;
                }

                return c.blobs.at(v.asString());
            };
        }

        p.name = toNew.apply(q(r, "name")).toStdString();
        p.source = c.blobs.at(r["source"].asString());
        return p;
    }
};

} // namespace updraft::test::corpus
