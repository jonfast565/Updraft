#include "updraft/uds/OpTable.h"

#include "updraft/uds/OpSpec.h"

#include <set>

namespace updraft::uds
{

std::vector<OpSpec> OpTable::build()
{
    std::vector<OpSpec> specs;

    auto add = [&](OpSpec s)
    {
        specs.push_back(std::move(s));
    };

    const std::vector<std::string> posix{ "macos", "linux", "haiku" };

    add({ "StrCpy", 2, 2, {}, { 0 }, {}, {}, false });
    add({ "StrCmp", 2, 4, {}, {}, { 2, 3 }, {}, false });
    add({ "IntOp", 4, 4, {}, { 0 }, {}, {}, false });
    add({ "Sleep", 1, 1, {}, {}, {}, {}, true });
    add({ "DetailPrint", 1, 1, {}, {}, {}, {}, false });
    add({ "MessageBox", 2, 6, { { "sd", 1 } }, {}, { 3, 5 }, {}, false, true });

    add({ "SetOutPath", 1, 1, {}, {}, {}, {}, true });
    add({ "File", 1, -1, { { "r", 0 }, { "x", 1 }, { "oname", 0 } }, {}, {}, {}, true });
    add({ "Delete", 1, 1, {}, {}, {}, {}, true });
    add({ "RMDir", 1, 1, { { "r", 0 } }, {}, {}, {}, true });
    add({ "Rename", 2, 2, {}, {}, {}, {}, true });
    add({ "CopyFiles", 2, 2, { { "r", 0 } }, {}, {}, {}, true });
    add({ "CreateDirectory", 1, 1, {}, {}, {}, {}, true });
    add({ "Chmod", 2, 2, {}, {}, {}, posix, true });
    add({ "Symlink", 2, 2, {}, {}, {}, posix, true });
    add({ "MacApplication", 2, 2, {}, {}, {}, { "macos" }, true });
    add({ "IfFileExists", 1, 3, {}, {}, { 1, 2 }, {}, false });

    add({ "FileWrite", 2, 2, { { "append", 0 } }, {}, {}, {}, true });
    add({ "FileReplace", 3, 3, {}, {}, {}, {}, true });
    add({ "WriteINIStr", 4, 4, {}, {}, {}, {}, true });
    add({ "ReadINIStr", 4, 4, {}, { 0 }, {}, {}, false });
    add({ "DeleteINIStr", 3, 3, {}, {}, {}, {}, true });
    add({ "JsonSet", 3, 3, {}, {}, {}, {}, true });
    add({ "JsonGet", 3, 3, {}, { 0 }, {}, {}, false });

    add({ "Exec", 1, 1, { { "words", 0 } }, {}, {}, {}, true, false, { 0 } });
    add({ "ExecWait", 1, 2, { { "timeout", 1 }, { "words", 0 } }, { 1 }, {}, {}, true, false, { 0 } });
    add({ "ExecCapture", 2, 3, { { "timeout", 1 }, { "words", 0 } }, { 1, 2 }, {}, {}, true, false, { 0 } });
    add({ "ReadEnvStr", 2, 2, {}, { 0 }, {}, {}, false });
    add({ "EnvSet", 3, 3, {}, {}, {}, {}, true });
    add({ "EnvDelete", 2, 2, {}, {}, {}, {}, true });
    add({ "EnvPathAppend", 2, 2, {}, {}, {}, {}, true });
    add({ "EnvPathPrepend", 2, 2, {}, {}, {}, {}, true });
    add({ "EnvPathRemove", 2, 2, {}, {}, {}, {}, true });

    const std::vector<std::string> win{ "windows" };

    for (const char* n : { "WriteRegStr", "WriteRegExpandStr", "WriteRegDWORD", "WriteRegQWORD" })
    {
        add({ n, 4, 4, {}, {}, {}, win, true });
    }

    add({ "ReadRegStr", 4, 4, {}, { 0 }, {}, win, false });
    add({ "DeleteRegValue", 3, 3, {}, {}, {}, win, true });
    add({ "DeleteRegKey", 2, 2, {}, {}, {}, win, true });
    add({ "CreateShortcut", 2, 3, { { "icon", 1 }, { "desc", 1 }, { "workdir", 1 } }, {}, {}, {}, true, false, { 2 } });
    add(
    {
        "RegisterFileAssoc",
        2,
        2,
        {
            { "desc", 1 },
            { "machine", 0 },
            { "icon", 1 },
            { "progid", 1 },
            { "mime", 1 },
            { "bundleid", 1 },
            { "default", 0 },
            { "policy", 0 }
        },
        {},
        {},
        {},
        true,
        false,
        { 1 }
    });
    add(
    {
        "AddUninstallEntry",
        5,
        5,
        { { "icon", 1 }, { "machine", 0 }, { "modify", 1 } },
        {},
        {},
        {},
        true,
        false,
        { 4 },
        { "modify" }
    });
    add(
    {
        "ServiceInstall",
        2,
        2,
        { { "start", 1 }, { "user", 0 }, { "desc", 1 }, { "account", 1 } },
        {},
        {},
        {},
        true,
        false,
        { 1 }
    });
    add({ "ServiceRemove", 1, 1, { { "user", 0 } }, {}, {}, {}, true });
    add({ "ServiceStart", 1, 1, { { "user", 0 } }, {}, {}, {}, true });
    add({ "ServiceStop", 1, 1, { { "user", 0 } }, {}, {}, {}, true });
    add({ "FirewallAllow", 1, 2, { { "port", 1 }, { "proto", 1 } }, {}, {}, {}, true });
    add({ "FirewallRemove", 1, 1, {}, {}, {}, {}, true });
    add(
    {
        "ScheduledTask",
        2,
        2,
        { { "trigger", 1 }, { "at", 1 }, { "args", 1 }, { "user", 0 } },
        {},
        {},
        {},
        true,
        false,
        {},
        { "args" }
    });
    add({ "ScheduledTaskRemove", 1, 1, { { "user", 0 } }, {}, {}, {}, true });
    add({ "RebootRequired", 0, 0, {}, {}, {}, {}, false });
    add({ "CheckDiskSpace", 2, 2, {}, { 0 }, {}, {}, false });
    add({ "OSVersion", 1, 1, {}, { 0 }, {}, {}, false });
    add({ "IsUserAdmin", 1, 1, {}, { 0 }, {}, {}, false });
    return specs;
}

std::string OpTable::lower(std::string_view s)
{
    std::string text(s);

    for (char& c : text)
    {
        if (c >= 'A' && c <= 'Z')
        {
            c = char(c - 'A' + 'a');
        }
    }

    return text;
}

const std::set<std::string, std::less<>>& OpTable::controls()
{
    static const std::set<std::string, std::less<>> s =
    {
        "goto", "call", "return", "abort", "quit", "var", "section", "sectionend", "function", "functionend", "page",
        "name", "version", "product", "installdir", "requestexecutionlevel", "wizardicon", "wizardimage", "wizardcolor",
        "activation", "requires", "macbundleid"
    };

    return s;
}

const std::vector<OpSpec>& OpTable::all()
{
    static const std::vector<OpSpec> built = build();

    return built;
}

const OpSpec* OpTable::find(std::string_view name)
{
    static const std::map<std::string, const OpSpec*, std::less<>> m = []
    {
        std::map<std::string, const OpSpec*, std::less<>> r;

        for (const OpSpec& s : all())
        {
            r.emplace(lower(s.name), &s);
        }

        return r;
    }();
    const auto it = m.find(lower(name));

    return it == m.end() ? nullptr : it->second;
}

bool OpTable::isControl(std::string_view n)
{
    return controls().count(n) > 0;
}

std::vector<std::string> OpTable::controlKeywords()
{
    return { controls().begin(), controls().end() };
}

} // namespace updraft::uds
