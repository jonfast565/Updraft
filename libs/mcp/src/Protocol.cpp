#include "updraft/mcp/Protocol.h"

#include "updraft/base/Crypto.h"

#include <algorithm>

namespace updraft::mcp
{

using base::Json;

namespace
{

const std::string kVersion = "io.modelcontextprotocol/protocolVersion";
const std::string kCapabilities = "io.modelcontextprotocol/clientCapabilities";
const std::string kServer = "io.modelcontextprotocol/serverInfo";
constexpr int kDepth = 32;
constexpr std::int64_t kListLasts = 60'000; // milliseconds a client may keep the list of tools

Json message(const Json& id) // without one when the request's could not be read
{
    Json json = Json().set("jsonrpc", "2.0");

    return id.isNull() ? json : json.set("id", id);
}

} // namespace

Json Protocol::words(const std::vector<std::string>& all)
{
    Json out = Json::Array{};

    for (const std::string& w : all)
    {
        out.push(w);
    }

    return out;
}

Json Protocol::who(const Protocol::About& a)
{
    return Json().set("name", a.name).set("version", a.version);
}

bool Protocol::isId(const Json& id)
{
    return id.integer() || (id.isString() && id.asString().size() <= 256);
}

const std::vector<std::string>& Protocol::versions()
{
    static const std::vector<std::string> all = { kNewest, "2025-11-25", "2025-06-18" };

    return all;
}

Protocol::Answer Protocol::error(const Json& id, int code, const std::string& why, int status, Json data)
{
    Json json = Json().set("code", code).set("message", why);

    if (!data.isNull())
    {
        json.set("data", std::move(data));
    }

    return { status, message(id).set("error", std::move(json)) };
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
    static constexpr std::string_view start = "=?base64?";
    static constexpr std::string_view end = "?=";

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
    const auto parsed = Json::parse(body, &why, { kDepth, true });

    if (!parsed)
    {
        return { error(Json(), kParse, "Not JSON: " + why), {} };
    }

    const bool request = parsed->contains("id");

    if (!parsed->isObject() || (*parsed)["jsonrpc"].asString() != "2.0" || !(*parsed)["method"].isString() ||
        (request && !isId((*parsed)["id"])) || (parsed->contains("params") && !(*parsed)["params"].isObject()))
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

    Asked asked
    {
        (*parsed)["id"],
        (*parsed)["method"].asString(),
        (*parsed)["params"],
        false
    };

    asked.modern = asked.params["_meta"][kVersion].isString();

    if (auto refused = refuse(asked, header))
    {
        return { std::move(refused), {} };
    }

    if (asked.method == "tools/call")
    {
        return call(asked, tools);
    }

    if (asked.method == "tools/list")
    {
        return { listed(asked, tools, m_about), {} };
    }

    if (asked.modern && asked.method == "server/discover")
    {
        return { discover(asked), {} };
    }

    if (!asked.modern && asked.method == "initialize")
    {
        return { initialize(asked), {} };
    }

    if (!asked.modern && asked.method == "ping")
    {
        return
        {
            Answer
            {
            200,
            message(asked.id).set("result", Json::Object{})
            },
            {}
        };
    }

    return { error(asked.id, kNoMethod, "Method not found", asked.modern ? 404 : 200), {} };
}

Protocol::Answer Protocol::discover(const Asked& a) const
{
    Json json = Json()
                    .set("supportedVersions", words(versions()))
                    .set("capabilities", Json().set("tools", Json::Object{}))
                    .set("ttlMs", kListLasts)
                    .set("cacheScope", "private");

    if (!m_about.instructions.empty())
    {
        json.set("instructions", m_about.instructions);
    }

    return { 200, message(a.id).set("result", result(std::move(json), true, m_about)) };
}

Protocol::Answer Protocol::initialize(const Asked& a) const
{
    const std::string& wanted = a.params["protocolVersion"].asString();
    const std::string version = wanted == versions()[2] ? wanted : versions()[1];
    Json json = Json()
                    .set("protocolVersion", version)
                    .set("capabilities", Json().set("tools", Json::Object{}))
                    .set("serverInfo", who(m_about));

    if (!m_about.instructions.empty())
    {
        json.set("instructions", m_about.instructions);
    }

    return { 200, message(a.id).set("result", std::move(json)) };
}

// The cursor is the name of the last tool that was told, so a list that changed meanwhile goes on where it belongs.
Protocol::Answer Protocol::listed(const Asked& a, const std::vector<Tool>& tools, const About& about)
{
    std::size_t at = 0;

    if (a.params.contains("cursor"))
    {
        const std::string& cursor = a.params["cursor"].asString();

        const auto hasName = [&](const Tool& t)
        {
            return t.name == cursor;
        };

        const auto it = std::ranges::find_if(tools, hasName);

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

    Json json = Json().set("tools", std::move(list));

    if (end < tools.size())
    {
        json.set("nextCursor", tools[end - 1].name);
    }

    if (a.modern)
    {
        json.set("ttlMs", kListLasts).set("cacheScope", "private");
    }

    return { 200, message(a.id).set("result", result(std::move(json), a.modern, about)) };
}

Protocol::Step Protocol::call(const Asked& a, const std::vector<Tool>& tools) const
{
    const std::string& name = a.params["name"].asString();

    const auto hasName = [&](const Tool& t)
    {
        return t.name == name;
    };

    const auto it = std::ranges::find_if(tools, hasName);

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

    Call call;
    call.tool = name;

    if (a.params.contains("arguments"))
    {
        call.arguments = a.params["arguments"];
    }

    call.m_id = a.id;
    call.m_modern = a.modern;
    call.m_about = m_about;

    if (const std::string why = it->takes.problem(call.arguments); !why.empty())
    {
        return { call.answer(Outcome::failed(why)), {} };
    }

    return { std::nullopt, std::move(call) };
}

Protocol::Answer Protocol::Call::answer(const Outcome& o) const
{
    const bool failed = !o.failure.empty();
    Json content = Json::Array{};

    content.push(Json().set("type", "text").set("text", failed ? o.failure : o.value.dump()));

    Json json = Json().set("content", std::move(content)).set("isError", failed);

    if (!failed)
    {
        json.set("structuredContent", o.value);
    }

    return { 200, message(m_id).set("result", result(std::move(json), m_modern, m_about)) };
}

} // namespace updraft::mcp
