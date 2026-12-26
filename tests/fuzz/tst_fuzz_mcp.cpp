// Mutated messages of the Model Context Protocol: each is answered or becomes a call that fits the tool's description.
#include "FuzzSupport.h"
#include "updraft/mcp/Protocol.h"

#include "Test.h"

using namespace updraft;
using base::Json;

class TstFuzzMcp {
public:
    void messages()
    {
        ::updraft::test::Random rng(0x3C9);
        mcp::Tool t{"greet", "Greet", "Says hello."};
        t.takes.add("name", mcp::Schema::text("", 20).needed()).add("ids", mcp::Schema::list("", mcp::Schema::whole("", 0, 9), 4)).add("how", mcp::Schema::object("", {{"loud", mcp::Schema::flag("")}}));
        const mcp::Protocol p({"test", "1", {}});
        const std::string version = "io.modelcontextprotocol/protocolVersion", newest = mcp::Protocol::kNewest;
        const std::string old = R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"greet","arguments":{"name":"Ada","ids":[1,2],"how":{"loud":true}}}})";
        const std::string fresh = R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"greet","arguments":{"name":"Ada"},"_meta":{")" + version + R"(":")" + newest + R"(","io.modelcontextprotocol/clientCapabilities":{}}}})";
        int calls = 0;
        for (int i = 0; i < kTextIters; ++i) {
            const bool modern = i % 2;
            const auto header = [&](const std::string &n) -> std::string { return !modern ? "" : n == "mcp-protocol-version" ? newest : n == "mcp-method" ? "tools/call" : n != "mcp-name" ? "" : i % 8 == 1 ? mutate(rng, "greet") : "greet"; };
            const auto s = p.take(mutate(rng, modern ? fresh : old), header, {t});
            REQUIRE(bool(s.answer) != bool(s.call));
            if (s.answer) { REQUIRE((s.answer->status >= 200 && s.answer->status < 500)); continue; }
            REQUIRE((s.call->tool == "greet" && t.takes.problem(s.call->arguments).empty()));
            REQUIRE(Json::parse(s.call->answer({s.call->arguments, {}}).body.dump()));
            ++calls;
        }
        REQUIRE(calls > 10);
    }
};

UPDRAFT_CASE(TstFuzzMcp, messages)
