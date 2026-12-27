#include "updraft/uds/ScriptWords.h"

#include "ScriptText.h"
#include "updraft/uds/OpSpec.h"
#include "updraft/uds/OpTable.h"

#include <map>

namespace updraft::uds
{

using Words = std::vector<std::string>;
using Table = std::map<std::string, Words, std::less<>>;

const Words& ScriptWords::builtinVariables()
{
    static const Words w =
    {
        "INSTDIR",
        "OUTDIR",
        "TEMP",
        "HOME",
        "PROGRAMFILES",
        "PROGRAMFILES64",
        "APPDATA",
        "LOCALAPPDATA",
        "DESKTOP",
        "SMPROGRAMS",
        "PROGRAMDATA",
        "APPDIR",
        "ACTIVATION",
        "EXEDIR",
        "PREV_VERSION",
        "INSTALL_MODE",
        "NAME",
        "VERSION",
        "PRODUCT",
        "LASTERROR"
    };

    return w;
}

const Words& ScriptWords::readOnlyVariables()
{
    static const Words w =
    {
        "PREV_VERSION",
        "INSTALL_MODE",
        "NAME",
        "VERSION",
        "PRODUCT",
        "EXEDIR"
    };

    return w;
}

const Words& ScriptWords::callbacks()
{
    static const Words w =
    {
        ".onInit",
        ".onInstSuccess",
        ".onInstFailed",
        ".onUpgrade",
        ".onDowngrade",
        ".onModifySuccess",
        "un.onInit",
        "un.onUninstall",
        "un.onUninstSuccess"
    };

    return w;
}

const Words& ScriptWords::pageTypes()
{
    static const Words w =
    {
        "welcome",
        "license",
        "directory",
        "components",
        "instfiles",
        "finish",
        "custom"
    };

    return w;
}

const Words& ScriptWords::fieldKinds()
{
    static const Words w =
    {
        "text",
        "check",
        "dir",
        "combo",
        "radio"
    };

    return w;
}

const Words& ScriptWords::directives()
{
    static const Words w =
    {
        "Product",
        "Name",
        "Version",
        "InstallDir",
        "RequestExecutionLevel",
        "WizardIcon",
        "WizardImage",
        "WizardColor",
        "MacBundleId",
        "Activation",
        "Requires",
        "Var",
        "LangString",
        "Page",
        "Section",
        "Function"
    };

    return w;
}

const Words& ScriptWords::blockWords()
{
    static const Words w =
    {
        "Goto",
        "Call",
        "Return",
        "Abort",
        "Quit"
    };

    return w;
}

const Words& ScriptWords::flowWords()
{
    static const Words w =
    {
        "If",
        "ElseIf",
        "Else",
        "EndIf",
        "While",
        "EndWhile",
        "ForEach",
        "EndForEach"
    };

    return w;
}

const Words& ScriptWords::predicates()
{
    static const Words w =
    {
        "IsWindows",
        "IsMacOS",
        "IsLinux",
        "IsHaiku",
        "FileExists",
        "DirExists",
        "Silent"
    };

    return w;
}

const Words& ScriptWords::preprocessor()
{
    static const Words w =
    {
        "!define",
        "!undef",
        "!ifdef",
        "!ifndef",
        "!if",
        "!else",
        "!endif",
        "!include",
        "!macro",
        "!macroend",
        "!insertmacro",
        "!error",
        "!warning"
    };

    return w;
}

Words ScriptWords::flags(std::string_view command)
{
    static const Table table =
    {
        { "section", { "/o", "/required" } },
        { "page", { "/validate" } },
        { "var", { "/GLOBAL" } },
        { "field", { "/required", "/pattern", "/options", "/if" } },
        { "requires", { "/dir", "/installer", "/args", "/detect" } },
        { "activation", { "/page", "/key", "/out", "/timeout", "/offline", "/deactivate" } }
    };

    if (const auto it = table.find(ScriptText::lower(command)); it != table.end())
    {
        return it->second;
    }

    const OpSpec* op = OpTable::find(command);

    if (!op)
    {
        return {};
    }

    Words out;

    for (const auto& [name, values] : op->flags)
    {
        out.push_back((name == "sd" ? "/SD" : "/" + name));
    }

    out.push_back("/nofail");
    return out;
}

const Words& ScriptWords::firstArgument(std::string_view command)
{
    static const Words hives =
    {
        "HKCU",
        "HKLM"
    };

    static const Words scopes =
    {
        "user",
        "system"
    };

    static const Words none;

    static const Table table =
    {
        { "page", pageTypes() },
        { "field", fieldKinds() },
        { "function", callbacks() },
        { "requestexecutionlevel", { "admin", "user" } },
        { "requires", { "os", "diskspace", "memory", "runtime", "command", "check" } },
        { "writeregstr", hives },
        { "writeregexpandstr", hives },
        { "writeregdword", hives },
        { "writeregqword", hives },
        { "deleteregvalue", hives },
        { "deleteregkey", hives },
        { "envset", scopes },
        { "envdelete", scopes },
        { "envpathappend", scopes },
        { "envpathprepend", scopes },
        { "envpathremove", scopes }
    };

    const auto it = table.find(ScriptText::lower(command));
    return it == table.end() ? none : it->second;
}

} // namespace updraft::uds
