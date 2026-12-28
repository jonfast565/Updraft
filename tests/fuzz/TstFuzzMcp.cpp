// Mutated messages of the Model Context Protocol: each is answered or becomes a call that fits the tool's description.
#include "FuzzSupport.h"
#include "support/Test.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandDraft.h"
#include "updraft/mcp/Protocol.h"

using namespace updraft;
using base::Json;

class TstFuzzMcp
{
public:
    void messages()
    {
        ::updraft::test::Random rng(0x3C9);

        mcp::Tool tool
        {
            "greet",
            "Greet",
            "Says hello."
        };

        tool.takes.add("name", mcp::Schema::text("", 20).needed())
            .add("ids", mcp::Schema::list("", mcp::Schema::whole("", 0, 9), 4))
            .add("how", mcp::Schema::object("", { { "loud", mcp::Schema::flag("") } }));

        const mcp::Protocol protocol({ "test", "1", {} });
        const std::string version = "io.modelcontextprotocol/protocolVersion";
        const std::string newest = mcp::Protocol::kNewest;
        const std::string old =
            R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"greet","arguments":{"name":"Ada","ids":[1,2],"how":{"loud":true}}}})";
        const std::string fresh =
            R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"greet","arguments":{"name":"Ada"},"_meta":{")" +
            version + R"(":")" + newest + R"(","io.modelcontextprotocol/clientCapabilities":{}}}})";
        int calls = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const bool modern = i % 2;

            const auto header = [&](const std::string& n) -> std::string
            {
                return !modern                       ? ""
                       : n == "mcp-protocol-version" ? newest
                       : n == "mcp-method"           ? "tools/call"
                       : n != "mcp-name"             ? ""
                       : i % 8 == 1                  ? mutate(rng, "greet")
                                                     : "greet";
            };

            const auto taken = protocol.take(mutate(rng, modern ? fresh : old), header, { tool });

            REQUIRE(bool(taken.answer) != bool(taken.call));

            if (taken.answer)
            {
                REQUIRE((taken.answer->status >= 200 && taken.answer->status < 500));
                continue;
            }

            REQUIRE((taken.call->tool == "greet" && tool.takes.problem(taken.call->arguments).empty()));
            REQUIRE(Json::parse(taken.call->answer({ taken.call->arguments, {} }).body.dump()));
            ++calls;
        }

        REQUIRE(calls > 10);
    }

    // What an AI proposes, and what a server hands on as a draft: taken only when it is all of what a person is shown.
    void drafts()
    {
        ::updraft::test::Random rng(0x3CA);
        const std::string wanted =
            R"({"action":"run-script","script":{"interpreter":"sh","body":"echo one","args":["a"],"timeout_sec":60},"machines":["0123456789abcdef"]})";
        const auto now = base::Time::now();
        std::string why;
        const auto good = fleet::CommandDraft::read(*Json::parse(wanted), "draft-1", 60, now, &why);

        REQUIRE_MESSAGE(good, why);

        const std::string payload = fleet::CommandCodec::encode(*good);

        REQUIRE_MESSAGE(fleet::CommandDraft::open(payload, &why), why);

        int read = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string text = mutate(rng, payload);

            why.clear();

            if (const auto draft = fleet::CommandDraft::open(text, &why))
            {
                REQUIRE(
                    (fleet::CommandCodec::encode(*draft) == text && draft->account == fleet::CommandDraft::kNobody));
            }
            else
            {
                REQUIRE(!why.empty());
            }

            const auto json = Json::parse(mutate(rng, wanted));

            if (!json)
            {
                continue;
            }

            why.clear();

            const auto made = fleet::CommandDraft::read(*json, "draft-1", 60, now, &why);

            REQUIRE_MESSAGE(bool(made) == why.empty(), why);

            if (!made)
            {
                continue;
            }

            REQUIRE_MESSAGE(fleet::CommandDraft::open(fleet::CommandCodec::encode(*made), &why), why);
            ++read;
        }

        REQUIRE(read > 10);
    }
};

UPDRAFT_CASE(TstFuzzMcp, messages)
UPDRAFT_CASE(TstFuzzMcp, drafts)
