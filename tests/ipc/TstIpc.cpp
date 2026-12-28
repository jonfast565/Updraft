// libs/ipc: the protocol and its line splitter. The std client and server meet in tst_ipc_server; the Qt server the
// agent window's tests use is tests/gui/ipc/tst_qt_ipc.
#include "support/Test.h"
#include "updraft/ipc/Client.h"
#include "updraft/ipc/Incoming.h"
#include "updraft/ipc/Protocol.h"

using namespace updraft;
using base::Json;

class TstIpc
{
public:
    void protocolRoundTrips()
    {
        const auto req =
            ipc::Protocol::parseRequest(ipc::Protocol::request(7, "status", Json::parse(R"({"a":1})").value()));

        REQUIRE(req);
        UPDRAFT_COMPARE(req->method, std::string("status"));
        UPDRAFT_COMPARE(req->id->asInt(), 7);
        UPDRAFT_COMPARE(req->params["a"].asInt(), 1);

        for (const char* bad : { "", "[]", "{}", R"({"method":1})", R"({"method":"x","params":[]})", "{not json" })
        {
            REQUIRE_MESSAGE(!ipc::Protocol::parseRequest(bad), bad);
        }

        UPDRAFT_COMPARE(ipc::Protocol::response(std::nullopt, ipc::Reply::fail("no")),
                        std::string(R"({"error":"no"})") + "\n"); // no id stays no id
        UPDRAFT_COMPARE(ipc::Protocol::response(Json(nullptr), ipc::Reply::ok()),
                        std::string(R"({"id":null,"result":{}})") + "\n");
        UPDRAFT_COMPARE(ipc::Protocol::parseIncoming(R"({"id":2,"error":5})").reply.error,
                        std::string("malformed error reply"));
        UPDRAFT_COMPARE(ipc::Protocol::parseIncoming(R"({"id":2.5,"result":{}})").kind, ipc::Incoming::Kind::Ignored);
        UPDRAFT_COMPARE(ipc::Protocol::parseIncoming(R"({"event":"e","params":{"x":1}})").kind,
                        ipc::Incoming::Kind::Event);
        REQUIRE(!ipc::Reply::fail("").error.empty()); // an empty error never reads as success
    }

    void splitterRefusesOverlongLines()
    {
        ipc::LineSplitter splitter;
        std::vector<std::string> lines;

        REQUIRE(splitter.feed("a\nb", &lines));
        UPDRAFT_COMPARE(lines, (std::vector<std::string>{ "a" }));
        REQUIRE(splitter.feed("c\n\n", &lines));
        UPDRAFT_COMPARE(lines, (std::vector<std::string>{ "a", "bc", "" }));
        REQUIRE(!splitter.feed(std::string(ipc::kMaxLine + 1, 'x'), &lines));

        ipc::LineSplitter lineSplitter;

        REQUIRE(!lineSplitter.feed(std::string(ipc::kMaxLine + 1, 'x') + "\n", &lines));
    }
};

UPDRAFT_CASE(TstIpc, protocolRoundTrips)
UPDRAFT_CASE(TstIpc, splitterRefusesOverlongLines)
