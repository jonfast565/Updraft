#include "updraft/mcp/Protocol.h"

#include "updraft/base/Crypto.h"

#include <algorithm>

namespace updraft::mcp
{

using base::Json;

namespace
{

const std::string kVersion = "io.modelcontextprotocol/protocolVersion",
                  kCapabilities = "io.modelcontextprotocol/clientCapabilities",
                  kServer = "io.modelcontextprotocol/serverInfo";
constexpr int kDepth = 32;
constexpr std::int64_t kListLasts = 60'000; // milliseconds a client may keep the list of tools

Json words(const std::vector<std::string>& all)
{
    Json out = Json::Array{};

    for (const std::string& w : all)
    {
        out.push(w);
    }

    return out;
}

Json who(const Protocol::About& a)
{
    return Json().set("name", a.name).set("version", a.version);
}

Json message(const Json& id) // without one when the request's could not be read
{
    Json m = Json().set("jsonrpc", "2.0");
    return id.isNull() ? m : m.set("id", id);
}

bool isId(const Json& id)
{
    return id.integer() || (id.isString() && id.asString().size() <= 256);
}

} // namespace

const std::vector<std::string>& Protocol::versions()
{
    static const std::vector<std::string> all = { kNewest, "2025-11-25", "2025-06-18" };
    return all;
}

Protocol::Answer Protocol::error(const Json& id, int code, const std::string& why, int status, Json data)
{
    Json e = Json().set("code", code).set("message", why);

    if (!data.isNull())
    {
        e.set("data", std::move(data));
    }

    return { status, message(id).set("error", std::move(e)) };
}

Json Protocol::result(Json body, bool modern, const About& about)
{
    if (modern)
    {
        body.set("resultType", "complete").set("_meta", Json().set(kServer, who(about)));
    }

    return body;
}

std::string Protocol::plain(const std::string& h)
{
    static constexpr std::string_view start = "=?base64?", end = "?=";

    if (h.size() < start.size() + end.size() || !h.starts_with(start) || !h.ends_with(end))
    {
        return h;
    }

    const auto text = base::Crypto::fromBase64Up(h.substr(start.size(), h.size() - start.size() - end.size()), 1024);
    return text ? *text : h;
}

Protocol::Answer Protocol::unsupported(const Asked& a, const std::string& version)
{
    return error(a.id, kUnsupported, "Unsupported protocol version", 400,
                 Json().set("supported", words(versions())).set("requested", version.substr(0, 40)));
}

std::optional<Protocol::Answer> Protocol::wrongHeaders(const Asked& a, const Header& header)
{
    const std::string version = header("mcp-protocol-version");
    if (version != a.params["_meta"][kVersion].asString())
    {
        return error(a.id, kHeaderMismatch,
                     "The header MCP-Protocol-Version is missing, or not what the message says.");
    }

    if (header("mcp-method") != a.method)
    {
        return error(a.id, kHeaderMismatch, "The header Mcp-Method is missing, or not what the message says.");
    }

    if (a.method == "tools/call" && plain(header("mcp-name")) != a.params["name"].asString())
    {
        return error(a.id, kHeaderMismatch, "The header Mcp-Name is missing, or not what the message says.");
    }

    return std::nullopt;
}

std::optional<Protocol::Answer> Protocol::refuse(const Asked& a, const Header& header) const
{
    const std::string version = header("mcp-protocol-version");

    if (!a.modern)
    {
        const bool known =
            version.empty() || version == versions()[1] || version == versions()[2] || a.method == "initialize";
        if (known)
        {
            return std::nullopt;
        }

        return version == kNewest ? error(a.id, kParams, "params._meta is missing") : unsupported(a, version);
    }

    if (auto wrong = wrongHeaders(a, header))
    {
        return wrong;
    }

    if (version != kNewest)
    {
        return unsupported(a, version);
    }

    if (!a.params["_meta"][kCapabilities].isObject())
    {
        return error(a.id, kParams, "params._meta must have " + kCapabilities);
    }

    return std::nullopt;
}

Protocol::Step Protocol::take(std::string_view body, const Header& header, const std::vector<Tool>& tools) const
{
    std::string why;
    const auto m = Json::parse(body, &why, { kDepth, true });

    if (!m)
    {
        return { error(Json(), kParse, "Not JSON: " + why), {} };
    }

    const bool request = m->contains("id");

    if (!m->isObject() || (*m)["jsonrpc"].asString() != "2.0" || !(*m)["method"].isString() ||
        (request && !isId((*m)["id"])) || (m->contains("params") && !(*m)["params"].isObject()))
    {
        return { error(Json(), kInvalid, "Expected one JSON-RPC 2.0 request"), {} };
    }

    if (!request)
    {
        return
        {
            Answer
            {
            202,
            Json()
            },
            {}
        }; // it was told something; there is nothing to do about it
    }

    Asked a
    {
        (*m)["id"],
        (*m)["method"].asString(),
        (*m)["params"],
        false
    };

    a.modern = a.params["_meta"][kVersion].isString();

    if (auto refused = refuse(a, header))
    {
        return { std::move(refused), {} };
    }

    if (a.method == "tools/call")
    {
        return call(a, tools);
    }

    if (a.method == "tools/list")
    {
        return { listed(a, tools, m_about), {} };
    }

    if (a.modern && a.method == "server/discover")
    {
        return { discover(a), {} };
    }

    if (!a.modern && a.method == "initialize")
    {
        return { initialize(a), {} };
    }

    if (!a.modern && a.method == "ping")
    {
        return
        {
            Answer
            {
            200,
            message(a.id).set("result", Json::Object{})
            },
            {}
        };
    }

    return { error(a.id, kNoMethod, "Method not found", a.modern ? 404 : 200), {} };
}

Protocol::Answer Protocol::discover(const Asked& a) const
{
    Json r = Json()
                 .set("supportedVersions", words(versions()))
                 .set("capabilities", Json().set("tools", Json::Object{}))
                 .set("ttlMs", kListLasts)
                 .set("cacheScope", "private");

    if (!m_about.instructions.empty())
    {
        r.set("instructions", m_about.instructions);
    }

    return { 200, message(a.id).set("result", result(std::move(r), true, m_about)) };
}

Protocol::Answer Protocol::initialize(const Asked& a) const
{
    const std::string& wanted = a.params["protocolVersion"].asString();
    const std::string version = wanted == versions()[2] ? wanted : versions()[1];
    Json r = Json()
                 .set("protocolVersion", version)
                 .set("capabilities", Json().set("tools", Json::Object{}))
                 .set("serverInfo", who(m_about));

    if (!m_about.instructions.empty())
    {
        r.set("instructions", m_about.instructions);
    }

    return { 200, message(a.id).set("result", std::move(r)) };
}

// The cursor is the name of the last tool that was told, so a list that changed meanwhile goes on where it belongs.
Protocol::Answer Protocol::listed(const Asked& a, const std::vector<Tool>& tools, const About& about)
{
    std::size_t at = 0;

    if (a.params.contains("cursor"))
    {
        const std::string& cursor = a.params["cursor"].asString();
        const auto it = std::find_if(tools.begin(), tools.end(),
                                     [&](const Tool& t)
                                     {
                                         return t.name == cursor;
                                     });

        if (it == tools.end())
        {
            return error(a.id, kParams, "Unknown cursor", a.modern ? 400 : 200);
        }

        at = std::size_t(it - tools.begin()) + 1;
    }

    Json list = Json::Array{};
    const std::size_t end = std::min(tools.size(), at + kPage);

    for (std::size_t i = at; i < end; ++i)
    {
        list.push(tools[i].toJson());
    }

    Json r = Json().set("tools", std::move(list));

    if (end < tools.size())
    {
        r.set("nextCursor", tools[end - 1].name);
    }

    if (a.modern)
    {
        r.set("ttlMs", kListLasts).set("cacheScope", "private");
    }

    return { 200, message(a.id).set("result", result(std::move(r), a.modern, about)) };
}

Protocol::Step Protocol::call(const Asked& a, const std::vector<Tool>& tools) const
{
    const std::string& name = a.params["name"].asString();
    const auto it = std::find_if(tools.begin(), tools.end(),
                                 [&](const Tool& t)
                                 {
                                     return t.name == name;
                                 });

    if (it == tools.end())
    {
        return
        {
            error(a.id, kParams,
                  "Unknown tool, or this access key may not use it: " +
                      (Tool::validName(name) ? name : std::string("?")),
                  a.modern ? 400 : 200),
            {}
        };
    }

    Call c;
    c.tool = name;

    if (a.params.contains("arguments"))
    {
        c.arguments = a.params["arguments"];
    }

    c.m_id = a.id;
    c.m_modern = a.modern;
    c.m_about = m_about;

    if (const std::string why = it->takes.problem(c.arguments); !why.empty())
    {
        return { c.answer(Outcome::failed(why)), {} };
    }

    return { std::nullopt, std::move(c) };
}

Protocol::Answer Protocol::Call::answer(const Outcome& o) const
{
    const bool failed = !o.failure.empty();
    Json content = Json::Array{};
    content.push(Json().set("type", "text").set("text", failed ? o.failure : o.value.dump()));
    Json r = Json().set("content", std::move(content)).set("isError", failed);

    if (!failed)
    {
        r.set("structuredContent", o.value);
    }

    return { 200, message(m_id).set("result", result(std::move(r), m_modern, m_about)) };
}

} // namespace updraft::mcp
