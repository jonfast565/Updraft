#include "updraft/uds/Registry.h"

#include "FileRegistry.h"
#include "LaunchServices.h"
#include "SystemCommand.h"
#include "updraft/base/Text.h"
#include "updraft/uds/RegistryStore.h"
#include "updraft/uds/RegValue.h"

namespace updraft::uds
{

using base::Json;
using base::Text;

std::string Registry::fold(const std::string& s)
{
    return Text::lowerUnicode(s);
}

std::string Registry::key(const std::string& hiveIn, const std::string& subkey)
{
    const std::string hive = Text::lower(hiveIn);

    if (hive != "hklm" && hive != "hkcu" && hive != "hkcr")
    {
        return {};
    }

    std::string sub = Text::replaceAll(subkey, "/", "\\");

    while (!sub.empty() && sub.front() == '\\')
    {
        sub.erase(0, 1);
    }

    while (!sub.empty() && sub.back() == '\\')
    {
        sub.pop_back();
    }

    if (sub.find('\n') != std::string::npos || sub.find('\0') != std::string::npos ||
        sub.find("\\\\") != std::string::npos)
    {
        return {};
    }

    std::string text;

    for (const char c : hive)
    {
        text += char(c - 'a' + 'A');
    }

    return sub.empty() ? text : text + '\\' + sub;
}

Json Registry::treeToJson(const RegTree& t)
{
    Json json = Json::Object{};

    for (const auto& [k, vals] : t)
    {
        Json object = Json::Object{};

        for (const auto& [name, value] : vals)
        {
            object.set(name, Json().set("t", value.type).set("v", value.data));
        }

        json.set(k, std::move(object));
    }

    return json;
}

bool Registry::valuesFromJson(const Json& values, std::map<std::string, RegValue>* out)
{
    if (!values.isObject())
    {
        return false;
    }

    for (const auto& [name, value] : values.object())
    {
        if (!value.isObject() || !value["t"].isString() || !value["v"].isString())
        {
            return false;
        }

        (*out)[name] = { value["t"].asString(), value["v"].asString() };
    }

    return true;
}

bool Registry::treeFromJson(const Json& json, RegTree* out)
{
    if (!json.isObject())
    {
        return false;
    }

    RegTree tree;

    for (const auto& [key, values] : json.object())
    {
        if (!valuesFromJson(values, &tree[key]))
        {
            return false;
        }
    }

    *out = std::move(tree);

    return true;
}

#if !(defined(UPDRAFT_WINDOWS_SUPPORT) && defined(_WIN32))
std::unique_ptr<RegistryStore> openNativeRegistry(std::string* err)
{
    if (err)
    {
        *err = "the Windows registry is not available on this platform";
    }

    return nullptr;
}

#else
std::unique_ptr<RegistryStore> openNativeRegistry(std::string* err); // RegistryWin.cpp
#endif
std::unique_ptr<RegistryStore> Registry::open(const std::string& sysRoot, std::string* err)
{
    if (sysRoot.empty())
    {
        return openNativeRegistry(err);
    }

    auto registry = std::make_unique<FileRegistry>(sysRoot);

    if (!registry->load(err))
    {
        return nullptr;
    }

    return registry;
}

Json Registry::valueUndo(const std::string& root, const std::string& key, const std::string& name, const RegValue* old,
                         bool keyExisted)
{
    return Json()
        .set("k", "reg_value")
        .set("root", root)
        .set("key", key)
        .set("name", name)
        .set("had", old != nullptr)
        .set("type", old ? old->type : std::string())
        .set("data", old ? old->data : std::string())
        .set("keyExisted", keyExisted);
}

Json Registry::treeUndo(const std::string& root, const RegTree& tree)
{
    return Json().set("k", "reg_tree").set("root", root).set("tree", treeToJson(tree));
}

std::string Registry::applyUndo(const Json& a)
{
    std::string err;
    const auto reg = open(a["root"].asString(), &err);

    if (!reg)
    {
        return err;
    }

    if (a["k"].asString() == "reg_tree")
    {
        RegTree tree;

        if (!treeFromJson(a["tree"], &tree))
        {
            return "the undo record's registry tree is damaged";
        }

        return reg->restoreTree(tree, &err) ? std::string() : err;
    }

    const std::string& key = a["key"].asString();
    const std::string& name = a["name"].asString();

    if (a["had"].asBool())
    {
        return reg->set(key, name, { a["type"].asString(), a["data"].asString() }, &err) ? std::string() : err;
    }

    if (!reg->removeValue(key, name, &err))
    {
        return err;
    }

    if (!a["keyExisted"].asBool())
    {
        reg->removeKeyIfEmpty(key);
    }

    return {};
}

std::string applyPlatformUndo(const Json& action, bool* handled)
{
    *handled = true;
    const std::string& text = action["k"].asString();

    if (text == "reg_value" || text == "reg_tree")
    {
        return Registry::applyUndo(action);
    }

    if (text == "service_remove")
    {
        return SystemCommand::applyServiceRemove(action);
    }

    if (text == "os_cmd")
    {
        return SystemCommand::applyUndo(action);
    }

    if (text == "ls_default")
    {
        return LaunchServices::applyUndo(action);
    }

    *handled = false;

    return {};
}

} // namespace updraft::uds
