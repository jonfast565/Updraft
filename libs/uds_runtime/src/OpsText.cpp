#include "updraft/uds/Files.h"
#include "updraft/uds/TextEdit.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/core/QtText.h"
#include "BuiltinOps.h"

#include <filesystem>

namespace updraft::uds {

namespace {
constexpr std::int64_t kMaxTextFile = 16 * 1024 * 1024;

std::string s(const QString &v) { return v.toStdString(); }
bool isFile(const std::string &path)
{
    std::error_code ec;
    return std::filesystem::is_regular_file(base::Fs::path(path), ec);
}

// Stores the file (creating it when `existed` is false) and records created files for the uninstaller.
OpOutcome store(OpEnv &env, const std::string &path, const std::string &data, bool existed)
{
    std::string err;
    const int mode = existed ? Files::modeOf(path) : -1;
    if (!Files::writeFile(path, data, mode, &err)) return OpOutcome::fail(QtText::fromStd(err));
    env.done();
    if (!existed) env.logInstall(QStringLiteral("file"), QtText::fromStd(path));
    return {};
}

bool loadText(const std::string &path, std::string *out, std::string *err)
{
    return Files::readFileLimited(path, kMaxTextFile, out, err);
}

OpOutcome fail(const std::string &why) { return OpOutcome::fail(QtText::fromStd(why)); }

OpOutcome opFileWrite(OpEnv &env, const OpArgs &a)
{
    const QString p = env.path(a.a[0]);
    bool existed = false;
    OpOutcome out;
    if (!env.beginWrite(QStringLiteral("FileWrite"), {p}, p, &existed, &out)) return out;
    std::string data, err;
    if (a.flag(QStringLiteral("append")) && existed && !loadText(s(p), &data, &err)) return fail(err);
    data += s(a.a[1]);
    return store(env, s(p), data, existed);
}

OpOutcome opFileReplace(OpEnv &env, const OpArgs &a)
{
    const QString p = env.path(a.a[0]);
    if (a.a[1].isEmpty()) return OpOutcome::fail(QStringLiteral("FileReplace: the text to find is empty"));
    std::string data, err;
    if (!isFile(s(p))) return OpOutcome::fail(QStringLiteral("%1 does not exist").arg(p));
    if (!loadText(s(p), &data, &err)) return fail(err);
    if (!base::Text::contains(data, s(a.a[1]))) return {};
    bool existed = false;
    OpOutcome out;
    if (!env.beginWrite(QStringLiteral("FileReplace"), {p}, p, &existed, &out)) return out;
    return store(env, s(p), base::Text::replaceAll(data, s(a.a[1]), s(a.a[2])), existed);
}

OpOutcome opWriteIni(OpEnv &env, const OpArgs &a)
{
    const QString p = env.path(a.a[0]);
    if (a.a[1].isEmpty() || a.a[2].isEmpty()) return OpOutcome::fail(QStringLiteral("WriteINIStr needs a section and a key"));
    std::string raw, err;
    if (isFile(s(p)) && !loadText(s(p), &raw, &err)) return fail(err);
    bool existed = false;
    OpOutcome out;
    if (!env.beginWrite(QStringLiteral("WriteINIStr"), {p, a.a[1], a.a[2]}, p, &existed, &out)) return out;
    IniText ini = IniText::parse(raw);
    ini.set(s(a.a[1]), s(a.a[2]), s(a.a[3]));
    return store(env, s(p), ini.serialize(), existed);
}

OpOutcome opDeleteIni(OpEnv &env, const OpArgs &a)
{
    const QString p = env.path(a.a[0]);
    std::string raw, err;
    if (!isFile(s(p))) return {};
    if (!loadText(s(p), &raw, &err)) return fail(err);
    IniText ini = IniText::parse(raw);
    if (!ini.get(s(a.a[1]), s(a.a[2]))) return {};
    bool existed = false;
    OpOutcome out;
    if (!env.beginWrite(QStringLiteral("DeleteINIStr"), {p, a.a[1], a.a[2]}, p, &existed, &out)) return out;
    ini.remove(s(a.a[1]), s(a.a[2]));
    return store(env, s(p), ini.serialize(), existed);
}

OpOutcome opReadIni(OpEnv &env, const OpArgs &a)
{
    const std::string p = s(env.path(a.a[1]));
    std::string raw, err;
    std::optional<std::string> v;
    if (isFile(p) && loadText(p, &raw, &err)) v = IniText::parse(raw).get(s(a.a[2]), s(a.a[3]));
    env.setVar(a.a[0], QtText::fromStd(v.value_or(std::string())));
    env.setVar(QStringLiteral("LASTERROR"), v ? QStringLiteral("0") : QStringLiteral("1"));
    return {};
}

OpOutcome opJsonSet(OpEnv &env, const OpArgs &a)
{
    const QString p = env.path(a.a[0]);
    std::string err;
    const auto path = JsonPath::parse(s(a.a[1]), &err);
    if (!path) return fail(err);
    auto val = JsonPath::value(s(a.a[2]), &err);
    if (!val) return fail(err);
    base::Json root = base::Json::Object{};
    if (isFile(s(p))) {
        std::string raw;
        if (!loadText(s(p), &raw, &err)) return fail(err);
        auto doc = JsonPath::document(raw, &err);
        if (!doc) return OpOutcome::fail(QStringLiteral("%1 is not valid JSON: %2").arg(p, QtText::fromStd(err)));
        root = std::move(*doc);
    }
    if (!path->set(root, std::move(*val), &err)) return fail(err);
    bool existed = false;
    OpOutcome out;
    if (!env.beginWrite(QStringLiteral("JsonSet"), {p, a.a[1]}, p, &existed, &out)) return out;
    return store(env, s(p), JsonPath::write(root), existed);
}

OpOutcome opJsonGet(OpEnv &env, const OpArgs &a)
{
    const std::string p = s(env.path(a.a[1]));
    std::string err;
    const auto path = JsonPath::parse(s(a.a[2]), &err);
    if (!path) return fail(err);
    std::string raw, result;
    bool found = false;
    if (isFile(p) && loadText(p, &raw, &err)) {
        if (const auto doc = JsonPath::document(raw, &err)) {
            if (const base::Json *v = path->get(*doc)) {
                found = true;
                result = JsonPath::text(*v);
            }
        }
    }
    env.setVar(a.a[0], QtText::fromStd(result));
    env.setVar(QStringLiteral("LASTERROR"), found ? QStringLiteral("0") : QStringLiteral("1"));
    return {};
}

} // namespace

void registerTextOps(OpRegistry &m)
{
    m.add(QStringLiteral("filewrite"), opFileWrite);
    m.add(QStringLiteral("filereplace"), opFileReplace);
    m.add(QStringLiteral("writeinistr"), opWriteIni);
    m.add(QStringLiteral("readinistr"), opReadIni);
    m.add(QStringLiteral("deleteinistr"), opDeleteIni);
    m.add(QStringLiteral("jsonset"), opJsonSet);
    m.add(QStringLiteral("jsonget"), opJsonGet);
}

} // namespace updraft::uds
