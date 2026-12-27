// The Model Context Protocol: both generations of it, wrong headers and versions, tools and what their descriptions refuse.
#include "updraft/base/TextCodec.h"
#include "updraft/base/Crypto.h"
#include "updraft/mcp/Protocol.h"

#include "Test.h"

#include <map>

using namespace updraft;
using namespace updraft::mcp;
using base::Json;

class TstMcp
{
    using Headers = std::map<std::string, std::string>;
    static constexpr const char* kMeta = "io.modelcontextprotocol/";

    static Json json(const std::string& text)
    {
        std::string why;
        const auto j = Json::parse(text, &why);
        REQUIRE_MESSAGE(j, (why + text));
        return *j;
    }

    static std::vector<Tool> tools(int more = 0)
    {
        Tool t
        {
            "greet",
            "Greet",
            "Says hello."
        };

        t.takes.add("name", Schema::text("Who", 10).needed()).add("times", Schema::whole("", 1, 3));
        std::vector<Tool> all{ t };

        for (int i = 0; i < more; ++i)
        {
            all.push_back({ "tool_" + std::to_string(i), "", "" });
        }

        return all;
    }

    static Json modern(const std::string& method, Json params = Json::Object{},
                       const std::string& version = Protocol::kNewest)
    {
        params.set("_meta", Json()
                                .set(std::string(kMeta) + "protocolVersion", version)
                                .set(std::string(kMeta) + "clientCapabilities", Json::Object{}));
        return Json().set("jsonrpc", "2.0").set("id", 1).set("method", method).set("params", std::move(params));
    }

    static Json older(const std::string& method, Json params = Json::Object{})
    {
        return Json().set("jsonrpc", "2.0").set("id", "a").set("method", method).set("params", std::move(params));
    }

    static Headers headersOf(const Json& m)
    {
        Headers h
        {
            {
                "mcp-protocol-version",
                m["params"]["_meta"][std::string(kMeta) + "protocolVersion"].asString()
            },
            {
                "mcp-method",
                m["method"].asString()
            }
        };

        if (m["params"].contains("name"))
        {
            h["mcp-name"] = m["params"]["name"].asString();
        }

        return h;
    }

    static Protocol::Step take(const std::string& body, const Headers& h, const std::vector<Tool>& all = tools())
    {
        return Protocol({ "test", "1", "Be kind." })
            .take(
                body,
                [&](const std::string& n)
                {
                    const auto it = h.find(n);
                    return it == h.end() ? std::string() : it->second;
                },
                all);
    }

    static Protocol::Answer answer(const Json& m, const Headers& h, const std::vector<Tool>& all = tools())
    {
        const auto s = take(m.dump(), h, all);
        REQUIRE(s.answer);
        return *s.answer;
    }

    static std::int64_t code(const Protocol::Answer& a) { return a.body["error"]["code"].asInt(); }

public:
    void theNewestIsStateless()
    {
        const Json d = modern("server/discover");
        const auto a = answer(d, headersOf(d));
        UPDRAFT_COMPARE(a.status, 200);
        const Json& r = a.body["result"];
        UPDRAFT_COMPARE(r["supportedVersions"][0].asString(), std::string("2026-07-28"));
        REQUIRE((r["capabilities"]["tools"].isObject() && r["instructions"].asString() == "Be kind." &&
                 r["resultType"].asString() == "complete" && r["cacheScope"].asString() == "private"));
        UPDRAFT_COMPARE(r["_meta"][std::string(kMeta) + "serverInfo"]["name"].asString(), std::string("test"));

        const Json call = modern("tools/call", Json().set("name", "greet").set("arguments", Json().set("name", "Ada")));
        const auto s = take(call.dump(), headersOf(call));
        REQUIRE((s.call && s.call->tool == "greet" && s.call->arguments["name"].asString() == "Ada"));
        const Json done = s.call->answer({ Json().set("said", "hello"), {} }).body["result"];
        REQUIRE((!done["isError"].asBool() && done["structuredContent"]["said"].asString() == "hello" &&
                 done["resultType"].asString() == "complete"));
        UPDRAFT_COMPARE(done["content"][0]["text"].asString(), std::string(R"({"said":"hello"})"));
        const Json failed = s.call->answer(Outcome::failed("no")).body["result"];
        REQUIRE((failed["isError"].asBool() && !failed.contains("structuredContent") &&
                 failed["content"][0]["text"].asString() == "no"));

        for (const char* gone : { "initialize", "ping", "resources/list", "nope" })
        {
            const Json m = modern(gone);
            const auto no = answer(m, headersOf(m));
            REQUIRE((no.status == 404 && code(no) == Protocol::kNoMethod));
        }
    }

    // What a proxy reads in the headers is what is done.
    void headersHaveToAgree()
    {
        const Json call = modern("tools/call", Json().set("name", "greet").set("arguments", Json().set("name", "Ada")));

        for (const char* one : { "mcp-protocol-version", "mcp-method", "mcp-name" })
        {
            for (const char* instead : { "", "other" })
            {
                Headers h = headersOf(call);
                h[one] = instead;
                const auto a = answer(call, h);
                REQUIRE_MESSAGE((a.status == 400 && code(a) == Protocol::kHeaderMismatch && a.body["id"].asInt() == 1),
                                one);
            }
        }

        Headers coded = headersOf(call);
        coded["mcp-name"] = "=?base64?" + base::Crypto::toBase64("greet") + "?=";
        REQUIRE(take(call.dump(), coded).call);

        const Json future = modern("tools/list", Json::Object{}, "2030-01-01");
        const auto no = answer(future, headersOf(future));
        REQUIRE((no.status == 400 && code(no) == Protocol::kUnsupported &&
                 no.body["error"]["data"]["requested"].asString() == "2030-01-01" &&
                 no.body["error"]["data"]["supported"].size() == 3));
        Json bare = modern("tools/list");
        bare.set("params", Json().set("_meta", Json().set(std::string(kMeta) + "protocolVersion", Protocol::kNewest)));
        UPDRAFT_COMPARE(code(answer(bare, headersOf(bare))), std::int64_t(Protocol::kParams));
    }

    void olderClientsIntroduceThemselves()
    {
        for (const auto& [asked, given] : std::map<std::string, std::string>
        {
            { "2025-06-18", "2025-06-18" },
            { "2025-11-25", "2025-11-25" },
            { "2024-11-05", "2025-11-25" },
            { "", "2025-11-25" }
        })
        {
            const auto a = answer(
                older("initialize", Json().set("protocolVersion", asked).set("capabilities", Json::Object{})), {});
            UPDRAFT_COMPARE(a.body["result"]["protocolVersion"].asString(), given);
            REQUIRE((a.body["id"].asString() == "a" && a.body["result"]["serverInfo"]["name"].asString() == "test" &&
                     !a.body["result"].contains("resultType")));
        }

        const auto told = answer(json(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"), {});
        REQUIRE((told.status == 202 && told.body.isNull()));

        const Headers h
        {
            {
                "mcp-protocol-version",
                "2025-06-18"
            }
        };

        REQUIRE(answer(older("ping"), h).body["result"].isObject());
        const Json listed = answer(older("tools/list"), h).body["result"];
        REQUIRE((listed["tools"].size() == 1 && !listed.contains("ttlMs") && !listed.contains("_meta")));
        const auto s = take(
            older("tools/call", Json().set("name", "greet").set("arguments", Json().set("name", "Ada"))).dump(), h);
        REQUIRE(s.call);
        REQUIRE(!s.call->answer({}).body["result"].contains("resultType"));
        UPDRAFT_COMPARE(code(answer(older("nope"), h)), std::int64_t(Protocol::kNoMethod));
        UPDRAFT_COMPARE(code(answer(older("tools/list"), { { "mcp-protocol-version", "2030-01-01" } })),
                        std::int64_t(Protocol::kUnsupported));
        REQUIRE(answer(older("tools/list"), { { "mcp-protocol-version", Protocol::kNewest } }).status ==
                400); // it says one thing and does another
    }

    void whatIsNoRequestIsRefused()
    {
        for (const char* bad :
             {
                 "", "{", "[]", "7", "null", R"([{"jsonrpc":"2.0","id":1,"method":"ping"}])",
                 R"({"id":1,"method":"ping"})", R"({"jsonrpc":"1.0","id":1,"method":"ping"})",
                 R"({"jsonrpc":"2.0","id":null,"method":"ping"})", R"({"jsonrpc":"2.0","id":1.5,"method":"ping"})",
                 R"({"jsonrpc":"2.0","id":{},"method":"ping"})", R"({"jsonrpc":"2.0","id":1})",
                 R"({"jsonrpc":"2.0","id":1,"method":7})", R"({"jsonrpc":"2.0","id":1,"method":"ping","params":[]})",
                 "{\"jsonrpc\":\"2.0\",\"id\":1,\"id\":2,\"method\":\"ping\"}"
             })
        {
            const auto s = take(bad, {});
            REQUIRE_MESSAGE((s.answer && s.answer->status == 400 && s.answer->body.contains("error")), bad);
        }

        std::string deep = R"({"jsonrpc":"2.0","id":1,"method":"ping","params":{"a":)";

        for (int i = 0; i < 100; ++i)
        {
            deep += '[';
        }

        for (int i = 0; i < 100; ++i)
        {
            deep += ']';
        }

        REQUIRE(take(deep + "}}", {}).answer->status == 400);
    }

    void argumentsAreCheckedByTheDescription()
    {
        const Schema s = Schema::object(
            "",
            {
                { "text", Schema::text("", 3).needed() },
                { "kind", Schema::choice("", { "a", "b" }).orNull() },
                { "n", Schema::whole("", 0, 5) },
                { "on", Schema::flag("") },
                { "list", Schema::list("", Schema::object("", { { "id", Schema::whole("", 1, 2).needed() } }), 2) },
                { "open", Schema::open("") }
            });
        const auto why = [&](const char* text)
        {
            return s.problem(json(text));
        };

        for (const char* good :
             { R"({"text":"abc"})", R"({"text":"","kind":null,"n":5,"on":false,"list":[{"id":1}],"open":{"x":1}})" })
        {
            UPDRAFT_COMPARE(why(good), std::string());
        }

        for (const auto& [bad, part] :
             std::map<std::string, std::string>
             {
                 { "{}", "text is missing" },
                 { "[]", "arguments must be an object" },
                 { R"({"text":"abcd"})", "too long" },
                 { R"({"text":7})", "text must be text" },
                 { R"({"text":null})", "text" },
                 { R"({"text":"a","kind":"c"})", "one of: a, b" },
                 { R"({"text":"a","n":6})", "0 to 5" },
                 { R"({"text":"a","n":1.5})", "whole" },
                 { R"({"text":"a","on":1})", "true or false" },
                 { R"({"text":"a","list":[{"id":1},{"id":3}]})", "list[1].id" },
                 { R"({"text":"a","list":[{"id":1},{"id":1},{"id":1}]})", "at most 2" },
                 { R"({"text":"a","list":[{"id":1,"x":1}]})", "list[0].x" },
                 { R"({"text":"a","open":[]})", "object" },
                 { R"({"text":"a","more":1})", "unknown argument 'more'" }
             })
        {
            REQUIRE_MESSAGE(why(bad.c_str()).find(part) != std::string::npos, (bad + " -> " + why(bad.c_str())));
        }

        const Json told = s.toJson();
        REQUIRE((told["additionalProperties"] == Json(false) && told["required"][0].asString() == "text" &&
                 told["properties"]["kind"]["type"].isArray() &&
                 told["properties"]["list"]["items"]["required"].size() == 1));

        // A wrong argument is the model's to put right, so it is a failed call; an unknown tool is an error of the protocol.
        const Json wrong = modern("tools/call",
                                  Json().set("name", "greet").set("arguments", Json().set("name", "much too long"))),
                   other = modern("tools/call", Json().set("name", "nope"));
        REQUIRE(answer(wrong, headersOf(wrong)).body["result"]["isError"].asBool());
        UPDRAFT_COMPARE(code(answer(other, headersOf(other))), std::int64_t(Protocol::kParams));
    }

    void longListsComeInPages()
    {
        const auto all = tools(150);
        std::vector<std::string> seen;

        std::string cursor;
        do
        {
            const Json m = modern("tools/list", cursor.empty() ? Json(Json::Object{}) : Json().set("cursor", cursor));
            const Json r = answer(m, headersOf(m), all).body["result"];

            for (const Json& t : r["tools"].array())
            {
                seen.push_back(t["name"].asString());
            }

            cursor = r["nextCursor"].asString();
        } while (!cursor.empty());

        REQUIRE((seen.size() == all.size() && seen.back() == "tool_149"));
        const Json bad = modern("tools/list", Json().set("cursor", "nope"));
        UPDRAFT_COMPARE(code(answer(bad, headersOf(bad), all)), std::int64_t(Protocol::kParams));
    }
};

UPDRAFT_CASE(TstMcp, theNewestIsStateless)
UPDRAFT_CASE(TstMcp, headersHaveToAgree)
UPDRAFT_CASE(TstMcp, olderClientsIntroduceThemselves)
UPDRAFT_CASE(TstMcp, whatIsNoRequestIsRefused)
UPDRAFT_CASE(TstMcp, argumentsAreCheckedByTheDescription)
UPDRAFT_CASE(TstMcp, longListsComeInPages)
