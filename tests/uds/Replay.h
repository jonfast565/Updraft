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
#include "support/FileInfo.h"
#include "Trees.h"
#include "updraft/base/Json.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Target.h"

#include <string>

namespace updraft::test::corpus
{

using base::Json;

inline std::string q(const Json& j, const char* key)
{
    return j[key].asString();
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
        const std::string inc = custom ? std::string("/corpus/inc")
                                       : trees.make(r["includeTree"], !r["includeRootCanonical"].asString().empty());
        const std::string pay = trees.make(r["payloadTree"], !r["payloadDirCanonical"].asString().empty());
        Paths toNew;

        toNew.add(std::string("@INC@"), inc);
        toNew.add(std::string("@PAY@"), pay);

        for (const std::string& d : { inc, ::updraft::test::FileInfo(inc).canonicalFilePath() })
        {
            replay.newToToken.add(d, "@INC@");
        }

        for (const std::string& d : { pay, ::updraft::test::FileInfo(pay).canonicalFilePath() })
        {
            replay.newToToken.add(d, "@PAY@");
        }

        uds::CompileOptions& compileOptions = replay.options;
        compileOptions.target = *uds::Target::parse(r["target"].asString());
        compileOptions.includeRoot = r["includeRoot"].asString().empty() ? std::string() : inc;
        compileOptions.payloadDir = r["payloadDir"].asString().empty() ? std::string() : pay;

        for (const auto& [k, v] : r["defines"].object())
        {
            compileOptions.defines[k] = toNew.apply(v.asString());
        }

        if (custom)
        {
            const Json reads = r["reads"];
            const Paths back = replay.newToToken;

            compileOptions.readFile = [reads, &c, back](const std::string& path) -> std::optional<std::string>
            {
                const Json& read = reads[back.apply(path)];

                if (!read.isString())
                {
                    return std::nullopt;
                }

                return c.blobs.at(read.asString());
            };
        }

        replay.name = toNew.apply(q(r, "name"));
        replay.source = c.blobs.at(r["source"].asString());
        return replay;
    }
};

} // namespace updraft::test::corpus
