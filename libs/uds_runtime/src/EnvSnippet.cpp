#include "updraft/uds/EnvSnippet.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::uds
{

using base::Json;
using base::Text;

namespace
{

constexpr std::string_view kModelPrefix = "# updraft-model: ";

} // namespace

std::vector<std::string> EnvSnippet::strings(const Json& a)
{
    std::vector<std::string> out;

    for (const Json& v : a.array())
    {
        out.push_back(v.asString());
    }

    return out;
}

Json EnvSnippet::array(const std::vector<std::string>& v)
{
    Json::Array object;

    for (const std::string& s : v)
    {
        object.emplace_back(s);
    }

    return Json(std::move(object));
}

std::string EnvSnippet::pathLine(const std::string& dir, bool first)
{
    const std::string path = first ? "\"$__updraft_d:$PATH\"" : "\"$PATH:$__updraft_d\"";

    return "__updraft_d=" + Text::shellQuote(dir) + "; case \":$PATH:\" in *\":$__updraft_d:\"*) ;; *) PATH=" + path +
           " ;; esac\n";
}

bool EnvSnippet::hasPath(const std::string& dir) const
{
    return std::find(append.begin(), append.end(), dir) != append.end() ||
           std::find(prepend.begin(), prepend.end(), dir) != prepend.end();
}

void EnvSnippet::removePath(const std::string& dir)
{
    std::erase(append, dir);
    std::erase(prepend, dir);
}

EnvSnippet EnvSnippet::fromShell(std::string_view text)
{
    EnvSnippet snippet;

    for (const std::string& line : Text::split(text, '\n'))
    {
        if (line.rfind(kModelPrefix, 0) != 0)
        {
            continue;
        }

        Json::ParseOptions options;
        options.refuseDuplicateKeys = false;
        const auto model = Json::parse(std::string_view(line).substr(kModelPrefix.size()), nullptr, options);

        if (!model || !model->isObject())
        {
            break;
        }

        for (const auto& [k, v] : (*model)["vars"].object())
        {
            snippet.vars[k] = v.asString();
        }

        snippet.append = strings((*model)["append"]);
        snippet.prepend = strings((*model)["prepend"]);
        break;
    }

    return snippet;
}

std::string EnvSnippet::toShell(const std::string& id) const
{
    Json varsJson = Json::Object{};

    for (const auto& [k, v] : vars)
    {
        varsJson.set(k, v);
    }

    const Json model = Json().set("vars", varsJson).set("append", array(append)).set("prepend", array(prepend));
    std::string text = "# Managed by Updraft for '" + id + "'. Edits are overwritten.\n";
    text += std::string(kModelPrefix) + model.dump() + "\n";

    for (const auto& [k, v] : vars)
    {
        text += "export " + k + "=" + Text::shellQuote(v) + "\n";
    }

    for (const std::string& d : prepend)
    {
        text += pathLine(d, true);
    }

    for (const std::string& d : append)
    {
        text += pathLine(d, false);
    }

    if (!append.empty() || !prepend.empty())
    {
        text += "export PATH; unset __updraft_d\n";
    }

    return text;
}

EnvSnippet EnvSnippet::fromPathsD(std::string_view text)
{
    EnvSnippet snippet;

    for (const std::string& line : Text::split(text, '\n'))
    {
        if (!line.empty())
        {
            snippet.append.push_back(Text::trimmedUnicode(line));
        }
    }

    return snippet;
}

std::string EnvSnippet::toPathsD() const
{
    std::string text;

    for (const std::string& d : prepend)
    {
        text += d + "\n";
    }

    for (const std::string& d : append)
    {
        text += d + "\n";
    }

    return text;
}

} // namespace updraft::uds
