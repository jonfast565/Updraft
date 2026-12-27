// IniText, JsonPath and EnvSnippet against the Qt code they replace (kept below in `reference`, as it was in
// OpsText.cpp and OpsEnvVars.cpp).
#include "updraft/uds/EnvSnippet.h"
#include "updraft/uds/TextEdit.h"

#include "Test.h"
#include "ContainerOps.h"
#include "JsonOps.h"
#include "TextOps.h"
#include "Utility.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include <cstdint>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

using namespace updraft::uds;
using updraft::base::Json;

namespace reference
{

struct Ini
{
    std::vector<std::string> lines;
    std::string eol = std::string("\n");

    static Ini parse(const std::string& raw)
    {
        Ini ini;
        std::string text = std::string(raw);

        if (::updraft::base::Text::contains(text, std::string("\r\n")))
        {
            ini.eol = std::string("\r\n");
        }

        text = ::updraft::base::Text::replaceAll(text, std::string(1, '\r'), "");
        ini.lines = ::updraft::base::Text::split(text, '\n');

        if (!ini.lines.empty() && ini.lines.back().empty())
        {
            ini.lines.pop_back();
        }

        return ini;
    }

    static bool header(const std::string& line, std::string* name)
    {
        const std::string t = ::updraft::base::Text::trimmed(line);

        if (t.size() < 2 || t.front() != '[' || t.back() != ']')
        {
            return false;
        }

        *name = ::updraft::base::Text::trimmed(::updraft::test::TextOps::mid(t, 1, std::ssize(t) - 2));
        return true;
    }

    std::pair<int, int> section(const std::string& sec) const
    {
        for (int i = 0; i < std::ssize(lines); ++i)
        {
            std::string n;
            if (header(lines[i], &n) && ::updraft::test::TextOps::compareCi(n, sec) == 0)
            {
                int j = i + 1;

                while (j < std::ssize(lines) && !header(lines[j], &n))
                {
                    ++j;
                }

                return { i + 1, j };
            }
        }

        return { -1, -1 };
    }

    int findKey(int b, int e, const std::string& key) const
    {
        for (int i = b; i < e; ++i)
        {
            const std::string t = ::updraft::base::Text::trimmed(lines[i]);

            if (t.empty() || t.starts_with(';') || t.starts_with('#'))
            {
                continue;
            }

            const int eq = static_cast<std::int64_t>(t.find('='));
            if (eq > 0 &&
                ::updraft::test::TextOps::compareCi(::updraft::base::Text::trimmed(t.substr(0, eq)), key) == 0)
            {
                return i;
            }
        }

        return -1;
    }

    void set(const std::string& sec, const std::string& key, const std::string& val)
    {
        const auto [b, e] = section(sec);
        const std::string line = key + '=' + val;

        if (b < 0)
        {
            if (!lines.empty() && !::updraft::base::Text::trimmed(lines.back()).empty())
            {
                ::updraft::test::ListOps::append(lines, { std::string() });
            }

            ::updraft::test::ListOps::append(lines, { '[' + sec + ']', line });
            return;
        }

        const int k = findKey(b, e, key);
        if (k >= 0)
        {
            lines[k] = line;
            return;
        }

        int at = e;

        while (at > b && ::updraft::base::Text::trimmed(lines[at - 1]).empty())
        {
            --at;
        }

        lines.insert(lines.begin() + at, line);
    }

    bool remove(const std::string& sec, const std::string& key)
    {
        const auto [b, e] = section(sec);

        if (b < 0)
        {
            return false;
        }

        const int k = findKey(b, e, key);

        if (k < 0)
        {
            return false;
        }

        lines.erase(lines.begin() + k);
        return true;
    }

    std::optional<std::string> get(const std::string& sec, const std::string& key) const
    {
        const auto [b, e] = section(sec);

        if (b < 0)
        {
            return std::nullopt;
        }

        const int k = findKey(b, e, key);

        if (k < 0)
        {
            return std::nullopt;
        }

        const std::string t = ::updraft::base::Text::trimmed(lines[k]);
        return ::updraft::base::Text::trimmed(
            ::updraft::test::TextOps::mid(t, static_cast<std::int64_t>(t.find('=')) + 1));
    }
};

struct Seg
{
    std::string key;
    int index = -1;

    bool isIndex() const { return index >= 0; }
};

bool parsePath(const std::string& path, std::vector<Seg>* out, std::string* err)
{
    static const ::updraft::test::Regex part(std::string("^([^\\[\\]]*)((?:\\[[0-9]+\\])*)$"));
    static const ::updraft::test::Regex idx(std::string("\\[([0-9]+)\\]"));

    if (path.empty())
    {
        *err = std::string("empty JSON path");
        return false;
    }

    for (const std::string& p : ::updraft::base::Text::split(path, '.'))
    {
        const auto m = part.match(p);

        if (!m.hasMatch() || (m.captured(1).empty() && m.captured(2).empty()))
        {
            *err = ::updraft::base::Text::qtArg(std::string("invalid JSON path '%1'"), path);
            return false;
        }

        if (!m.captured(1).empty())
        {
            (*out).push_back({ m.captured(1), -1 });
        }

        auto it = idx.globalMatch(m.captured(2));
        while (it.hasNext())
        {
            bool ok = false;
            const int n = ::updraft::test::TextOps::toInt(it.next().captured(1), &ok);

            if (!ok || n > 100000)
            {
                *err = ::updraft::base::Text::qtArg(std::string("array index out of range in '%1'"), path);
                return false;
            }

            (*out).push_back({ std::string(), n });
        }
    }

    return true;
}

::updraft::base::Json setPath(const ::updraft::base::Json& cur, const std::vector<Seg>& segs, int i,
                              const ::updraft::base::Json& val, std::string* err)
{
    if (i == std::ssize(segs))
    {
        return val;
    }

    const Seg& s = segs[i];

    if (s.isIndex())
    {
        if (!cur.isArray() && !cur.isNull() && !cur.isNull())
        {
            *err = ::updraft::base::Text::qtArg(std::string("value is not an array at [%1]"), std::to_string(s.index));
            return ::updraft::base::Json();
        }

        ::updraft::base::Json arr = cur;

        if (s.index > std::ssize(arr))
        {
            *err = ::updraft::base::Text::qtArg(std::string("array index %1 is past the end"), std::to_string(s.index));
            return ::updraft::base::Json();
        }

        const ::updraft::base::Json child =
            setPath(s.index < std::ssize(arr) ? arr[s.index] : ::updraft::base::Json(nullptr), segs, i + 1, val, err);

        if (!err->empty())
        {
            return ::updraft::base::Json();
        }

        if (s.index == std::ssize(arr))
        {
            arr.push(child);
        }
        else
        {
            ::updraft::test::JsonOps::setAt(arr, s.index, child);
        }

        return arr;
    }

    if (!cur.isObject() && !cur.isNull() && !cur.isNull())
    {
        *err = ::updraft::base::Text::qtArg(std::string("value is not an object at '%1'"), s.key);
        return ::updraft::base::Json();
    }

    ::updraft::base::Json obj = cur;
    const ::updraft::base::Json child = setPath(obj[s.key], segs, i + 1, val, err);

    if (!err->empty())
    {
        return ::updraft::base::Json();
    }

    obj.set(s.key, child);
    return obj;
}

} // namespace reference

namespace
{

} // namespace

class TstUdsTextEdit
{
public:
    // Mutation fuzz: paths and INI bytes with random edits; the path parser accepts exactly what Qt's did.
    void mutatedInputs()
    {
        ::updraft::test::Random r(7);
        const std::string alphabet = "ab.[]0123456789x]\xc3\xa9 [\x00";
        const std::string seeds[] = { "a.b[2].c", "[0][1]", "x[100000]", "a.b", "é[3].k" };
        for (int i = 0; i < 20000; ++i)
        {
            std::string s = seeds[r.bounded(int(std::size(seeds)))];

            for (int m = r.bounded(4); m >= 0; --m)
            {
                const int at = s.empty() ? 0 : r.bounded(int(s.size()) + 1);
                switch (r.bounded(3))
                {
                case 0:
                    s.insert(at, 1, alphabet[r.bounded(int(alphabet.size()))]);
                    break;
                case 1:
                    if (at < std::ssize(s))
                    {
                        s.erase(at, 1);
                    }

                    break;
                default:
                    if (at < std::ssize(s))
                    {
                        s[at] = alphabet[r.bounded(int(alphabet.size()))];
                    }
                }
            }

            const std::string path = std::string(s);
            std::vector<reference::Seg> segs;
            std::string qe;
            std::string e;
            const bool qtOk = reference::parsePath(path, &segs, &qe);
            const auto mine = JsonPath::parse(path, &e);
            REQUIRE_MESSAGE(qtOk == bool(mine), ::updraft::base::Crypto::toHex(s).c_str());

            if (!qtOk)
            {
                UPDRAFT_COMPARE(e, qe);
            }

            IniText ini = IniText::parse(std::string(s.c_str(), std::size_t(s.size())));
            ini.set("a", "b", "c");
            REQUIRE(ini.get("a", "b").value_or("") == "c");
        }
    }
};

UPDRAFT_CASE(TstUdsTextEdit, mutatedInputs)
