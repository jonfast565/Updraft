// +--------------------------------------------------------------------------------------------------+
// | File:        McpTools.h                                                                          |
// | Description: What /mcp offers: one table.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ToolEffect.h"
#include "updraft/accounts/Endpoint.h"
#include "updraft/httpserver/Query.h"
#include "updraft/httpserver/Request.h"
#include "updraft/mcp/Outcome.h"
#include "updraft/mcp/Tool.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What /mcp offers: one table. Each tool is one request of the console API (accounts::EndpointTable), so rights, checks
// and the server's record are those of the endpoint, and nothing is decided here. An endpoint is either in this table
// or in leftOut() with the reason; a test says when one is in neither.
class McpTools
{
public:
    using Json = updraft::base::Json;
    using Request = updraft::http::Request;
    using Schema = updraft::mcp::Schema;
    using Outcome = updraft::mcp::Outcome;

    struct Reply
    {
        int status = 0;
        Json body;
        Outcome outcome() const; // what the endpoint said, for the model
    };

    // How a tool that is more than one request does its work (McpEdits).
    struct Work
    {
        std::function<Reply(const Request&)> ask; // as whoever's key it is
        std::function<Reply(const Request&)>
            look; // reads all of a list that is to be changed; what it says is never handed on
        std::function<std::optional<std::string>(const std::string& name)>
            published; // a file of the update folder, as anyone may read it
    };

    using Run = Outcome (*)(const Json& arguments, const Work& work);

    enum class Place
    {
        Path,
        Query,
        Body
    };

    struct Param
    {
        std::string name;
        Place place;
        Schema schema;
        std::string as = {}; // its name at the endpoint, when that is another
    };

    struct Entry
    {
        updraft::mcp::Tool tool;
        // "" both: it needs no endpoint, only the scope `read`
        std::string_view method;
        std::string_view pattern;
        std::vector<Param> params;
        std::string list;  // the member that is told in pages, "" = none
        Run run = nullptr; // null: the endpoint is asked once
    };

    struct Left
    {
        std::string_view method;
        std::string_view pattern;
        std::string_view why;
    };

    static const std::vector<Entry>& all();
    static const Entry* find(std::string_view name);
    static const std::vector<Left>& leftOut();
    // Null for a tool without one.
    static const updraft::accounts::Endpoint* endpoint(const Entry& e);

    static std::optional<Request> request(const Entry& entry, const Json& arguments, std::string* why);
    static Request plain(std::string_view method, std::string_view path, const Json& body = {});

    static constexpr int kUsualPage = 50;
    static constexpr int kLongestPage = 500;

private:
    static McpTools::Param query(const char* name, updraft::mcp::Schema schema, const char* as = "");
    static McpTools::Param machine();
    static McpTools::Param command();
    static McpTools::Param after();
    static McpTools::Param revision(const char* from);
    static updraft::mcp::Schema names(const char* about, std::size_t most = 1000);
    static updraft::mcp::Schema target();
    static updraft::mcp::Schema packageNames();
    static std::vector<McpTools::Param> with(std::vector<McpTools::Param> a, std::vector<McpTools::Param> more);
    static std::vector<McpTools::Param> scriptParams();
    static std::vector<McpTools::Param> draft(std::vector<McpTools::Param> own);
    static std::vector<McpTools::Param> now(std::vector<McpTools::Param> own);
    static McpTools::Entry entry(ToolEffect kind, const char* name, const char* title, const char* about,
                                 std::string_view method, std::string_view pattern,
                                 std::vector<McpTools::Param> params = {}, const char* list = "",
                                 McpTools::Run run = nullptr);

    static std::vector<Entry> made();
    static bool pathPart(const std::string& s);
    static std::string queryText(const Json& argument); // as it stands in a query, "" = left out
};
