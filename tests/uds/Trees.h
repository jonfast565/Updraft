// +--------------------------------------------------------------------------------------------------+
// | File:        Trees.h                                                                             |
// | Description: Folder trees written once per distinct content.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Corpus.h"
#include "support/Dir.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/TempDir.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <cstdint>
#include <map>
#include <string>

namespace updraft::test::corpus
{

using base::Json;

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

            if (e.contains("to")) // a link inside the tree, also to what is not there
            {
                ::updraft::test::File::link(dir + '/' + e["to"].asString(), path);
                continue;
            }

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

} // namespace updraft::test::corpus
