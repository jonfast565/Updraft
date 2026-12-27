#include "BuiltinOps.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/IniText.h"
#include "updraft/uds/JsonPath.h"

#include <filesystem>

namespace updraft::uds
{

namespace
{

constexpr std::int64_t kMaxTextFile = 16 * 1024 * 1024;

using base::Text;

bool isFile(const std::string& path)
{
    std::error_code ec;
    return std::filesystem::is_regular_file(base::Fs::path(path), ec);
}

// Text from a file goes into variables and messages as Qt read it: valid UTF-8, no leading byte order mark.
OpOutcome fail(const std::string& why)
{
    return OpOutcome::fail(Text::readUtf8(why));
}

// Stores the file (creating it when `existed` is false) and records created files for the uninstaller.
OpOutcome store(OpEnv& env, const std::string& path, const std::string& data, bool existed)
{
    std::string err;
    const int mode = existed ? Files::modeOf(path) : -1;
    if (!Files::writeFile(path, data, mode, &err))
    {
        return fail(err);
    }

    env.done();

    if (!existed)
    {
        env.logInstall("file", path);
    }

    return {};
}

bool loadText(const std::string& path, std::string* out, std::string* err)
{
    return Files::readFileLimited(path, kMaxTextFile, out, err);
}

void setResult(OpEnv& env, const std::string& var, const std::optional<std::string>& v)
{
    env.setVar(var, Text::readUtf8(v.value_or(std::string())));
    env.setVar("LASTERROR", v ? "0" : "1");
}

OpOutcome opFileWrite(OpEnv& env, const OpArgs& a)
{
    const std::string path = env.path(a.a[0]);
    bool existed = false;

    OpOutcome out;
    if (!env.beginWrite("FileWrite", { path }, path, &existed, &out))
    {
        return out;
    }

    std::string data;

    std::string err;
    if (a.flag("append") && existed && !loadText(path, &data, &err))
    {
        return fail(err);
    }

    data += a.a[1];
    return store(env, path, data, existed);
}

OpOutcome opFileReplace(OpEnv& env, const OpArgs& a)
{
    const std::string path = env.path(a.a[0]);

    if (a.a[1].empty())
    {
        return fail("FileReplace: the text to find is empty");
    }

    std::string data;
    std::string err;

    if (!isFile(path))
    {
        return fail(path + " does not exist");
    }

    if (!loadText(path, &data, &err))
    {
        return fail(err);
    }

    if (!Text::contains(data, a.a[1]))
    {
        return {};
    }

    bool existed = false;

    OpOutcome out;
    if (!env.beginWrite("FileReplace", { path }, path, &existed, &out))
    {
        return out;
    }

    return store(env, path, Text::replaceAll(data, a.a[1], a.a[2]), existed);
}

OpOutcome opWriteIni(OpEnv& env, const OpArgs& a)
{
    const std::string path = env.path(a.a[0]);

    if (a.a[1].empty() || a.a[2].empty())
    {
        return fail("WriteINIStr needs a section and a key");
    }

    std::string raw;

    std::string err;
    if (isFile(path) && !loadText(path, &raw, &err))
    {
        return fail(err);
    }

    bool existed = false;

    OpOutcome out;
    if (!env.beginWrite("WriteINIStr", { path, a.a[1], a.a[2] }, path, &existed, &out))
    {
        return out;
    }

    IniText ini = IniText::parse(raw);
    ini.set(a.a[1], a.a[2], a.a[3]);
    return store(env, path, ini.serialize(), existed);
}

OpOutcome opDeleteIni(OpEnv& env, const OpArgs& a)
{
    const std::string path = env.path(a.a[0]);
    std::string raw;
    std::string err;

    if (!isFile(path))
    {
        return {};
    }

    if (!loadText(path, &raw, &err))
    {
        return fail(err);
    }

    IniText ini = IniText::parse(raw);

    if (!ini.get(a.a[1], a.a[2]))
    {
        return {};
    }

    bool existed = false;

    OpOutcome out;
    if (!env.beginWrite("DeleteINIStr", { path, a.a[1], a.a[2] }, path, &existed, &out))
    {
        return out;
    }

    ini.remove(a.a[1], a.a[2]);
    return store(env, path, ini.serialize(), existed);
}

OpOutcome opReadIni(OpEnv& env, const OpArgs& a)
{
    const std::string path = env.path(a.a[1]);
    std::string raw;
    std::string err;
    std::optional<std::string> v;

    if (isFile(path) && loadText(path, &raw, &err))
    {
        v = IniText::parse(raw).get(a.a[2], a.a[3]);
    }

    setResult(env, a.a[0], v);
    return {};
}

OpOutcome opJsonSet(OpEnv& env, const OpArgs& a)
{
    const std::string text = env.path(a.a[0]);
    std::string err;
    const auto path = JsonPath::parse(a.a[1], &err);

    if (!path)
    {
        return fail(err);
    }

    auto val = JsonPath::value(a.a[2], &err);

    if (!val)
    {
        return fail(err);
    }

    base::Json root = base::Json::Object{};

    if (isFile(text))
    {
        std::string raw;

        if (!loadText(text, &raw, &err))
        {
            return fail(err);
        }

        auto doc = JsonPath::document(raw, &err);

        if (!doc)
        {
            return fail(text + " is not valid JSON: " + Text::readUtf8(err));
        }

        root = std::move(*doc);
    }

    if (!path->set(root, std::move(*val), &err))
    {
        return fail(err);
    }

    bool existed = false;

    OpOutcome out;
    if (!env.beginWrite("JsonSet", { text, a.a[1] }, text, &existed, &out))
    {
        return out;
    }

    return store(env, text, JsonPath::write(root), existed);
}

OpOutcome opJsonGet(OpEnv& env, const OpArgs& a)
{
    const std::string text = env.path(a.a[1]);
    std::string err;
    const auto path = JsonPath::parse(a.a[2], &err);

    if (!path)
    {
        return fail(err);
    }

    std::string raw;
    std::optional<std::string> result;

    if (isFile(text) && loadText(text, &raw, &err))
    {
        if (const auto doc = JsonPath::document(raw, &err))
        {
            if (const base::Json* json = path->get(*doc))
            {
                result = JsonPath::text(*json);
            }
        }
    }

    setResult(env, a.a[0], result);
    return {};
}

} // namespace

void registerTextOps(OpRegistry& m)
{
    m.add("filewrite", opFileWrite);
    m.add("filereplace", opFileReplace);
    m.add("writeinistr", opWriteIni);
    m.add("readinistr", opReadIni);
    m.add("deleteinistr", opDeleteIni);
    m.add("jsonset", opJsonSet);
    m.add("jsonget", opJsonGet);
}

} // namespace updraft::uds
