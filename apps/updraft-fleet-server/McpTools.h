#pragma once
#include "updraft/accounts/EndpointTable.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/mcp/Tool.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What /mcp offers: one table. Each tool is one request of the console API (accounts::EndpointTable), so rights, checks and the server's record are
// those of the endpoint, and nothing is decided here. An endpoint is either in this table or in leftOut() with the reason; a test says when one is in neither.
class McpTools {
public:
    using Json = updraft::base::Json;
    using Request = updraft::http::Request;
    using Schema = updraft::mcp::Schema;
    using Outcome = updraft::mcp::Outcome;

    struct Reply {
        int status = 0;
        Json body;
        Outcome outcome() const;             // what the endpoint said, for the model
    };
    // How a tool that is more than one request does its work (McpEdits).
    struct Work {
        std::function<Reply(const Request &)> ask;                                    // as whoever's key it is
        std::function<Reply(const Request &)> look;                                   // reads all of a list that is to be changed; what it says is never handed on
        std::function<std::optional<std::string>(const std::string &name)> published; // a file of the update folder, as anyone may read it
    };
    using Run = Outcome (*)(const Json &arguments, const Work &work);

    enum class Place { Path, Query, Body };
    struct Param {
        std::string name;
        Place place;
        Schema schema;
        std::string as = {};                 // its name at the endpoint, when that is another
    };
    struct Entry {
        updraft::mcp::Tool tool;
        std::string_view method, pattern;    // "" both: it needs no endpoint, only the scope `read`
        std::vector<Param> params;
        std::string list;                    // the member that is told in pages, "" = none
        Run run = nullptr;                   // null: the endpoint is asked once
    };
    struct Left { std::string_view method, pattern, why; };

    static const std::vector<Entry> &all();
    static const Entry *find(std::string_view name);
    static const std::vector<Left> &leftOut();
    // Null for a tool without one.
    static const updraft::accounts::Endpoint *endpoint(const Entry &e);

    static std::optional<Request> request(const Entry &e, const Json &arguments, std::string *why);
    static Request plain(std::string_view method, std::string_view path, const Json &body = {});

    static constexpr int kUsualPage = 50, kLongestPage = 500;

private:
    static std::vector<Entry> made();
    static bool pathPart(const std::string &s);
};
