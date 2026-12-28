// +--------------------------------------------------------------------------------------------------+
// | File:        Replay.h                                                                            |
// | Description: One record's compile: its options with the folders rebuilt here, and how to name    |
// |              those folders back.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Corpus.h"
#include "Paths.h"
#include "Trees.h"
#include "updraft/base/Json.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Target.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

namespace updraft::test::corpus
{

using base::Json;

inline QString q(const Json& j, const char* key)
{
    return QString::fromStdString(j[key].asString());
}

// One record's compile: its options with the folders rebuilt here, and how to name those folders back.
struct Replay
{
    uds::CompileOptions options;
    std::string name;
    std::string source;
    Paths newToToken;

    static Replay prepare(const Json& r, Trees& trees, const Corpus& c)
    {
        Replay replay;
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
            replay.newToToken.add(d, "@INC@");
        }

        for (const QString& d : { pay, QFileInfo(pay).canonicalFilePath() })
        {
            replay.newToToken.add(d, "@PAY@");
        }

        uds::CompileOptions& compileOptions = replay.options;
        compileOptions.target = *uds::Target::parse(r["target"].asString());
        compileOptions.includeRoot = r["includeRoot"].asString().empty() ? std::string() : inc.toStdString();
        compileOptions.payloadDir = r["payloadDir"].asString().empty() ? std::string() : pay.toStdString();

        for (const auto& [k, v] : r["defines"].object())
        {
            compileOptions.defines[k] = toNew.apply(QString::fromStdString(v.asString())).toStdString();
        }

        if (custom)
        {
            const Json reads = r["reads"];
            const Paths back = replay.newToToken;

            compileOptions.readFile = [reads, &c, back](const std::string& path) -> std::optional<std::string>
            {
                const Json& read = reads[back.apply(QString::fromStdString(path)).toStdString()];

                if (!read.isString())
                {
                    return std::nullopt;
                }

                return c.blobs.at(read.asString());
            };
        }

        replay.name = toNew.apply(q(r, "name")).toStdString();
        replay.source = c.blobs.at(r["source"].asString());
        return replay;
    }
};

} // namespace updraft::test::corpus
