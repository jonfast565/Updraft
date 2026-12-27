#include "Packer.h"

#include "../fuzz/FuzzSupport.h"
#include "Corpus.h"
#include "support/TestUtil.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"

#include <map>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::test::corpus;

base::Json Packer::tokenize(const base::Json& r)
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

    const auto isBefore = [](const auto& a, const auto& b)
    {
        return a.first.size() > b.first.size();
    };

    std::ranges::sort(roots, isBefore);
    return walk(r, roots);
}

bool Packer::isPrivate(std::string_view text)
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

bool Packer::blobsOf(const base::Json& r, const std::string& raw, std::map<std::string, std::string>* out)
{
    std::vector<std::string> ids{ r["source"].asString() };

    for (const char* t : { "includeTree", "payloadTree" })
    {
        for (const base::Json& e : r[t].array())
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

std::string Packer::replaced(std::string s, const std::vector<std::pair<std::string, std::string>>& roots)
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

base::Json Packer::walk(const base::Json& j, const std::vector<std::pair<std::string, std::string>>& roots)
{
    if (j.isString())
    {
        return base::Json(replaced(j.asString(), roots));
    }

    if (j.isArray())
    {
        base::Json array = base::Json::Array();

        for (const base::Json& x : j.array())
        {
            array.push(walk(x, roots));
        }

        return array;
    }

    if (!j.isObject())
    {
        return j;
    }

    base::Json object = base::Json::Object();

    for (const auto& [k, v] : j.object())
    {
        object.set(replaced(k, roots), walk(v, roots));
    }

    return object;
}
