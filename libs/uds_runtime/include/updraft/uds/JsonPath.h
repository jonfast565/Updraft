// +--------------------------------------------------------------------------------------------------+
// | File:        JsonPath.h                                                                          |
// | Description: A path into a JSON document for JsonSet and JsonGet: "a.b[2].c" (object keys and    |
// |              array indexes).                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/uds_runtime/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds
{

// A path into a JSON document for JsonSet and JsonGet: "a.b[2].c" (object keys and array indexes).
class UPDRAFT_UDS_RUNTIME_EXPORT JsonPath
{
public:
    struct Segment
    {
        std::string key;
        int index = -1;

        bool isIndex() const { return index >= 0; }
    };

    static std::optional<JsonPath> parse(const std::string& path, std::string* err);
    // Sets the value, creating objects and arrays on the way; an index may be at most one past an array's end.
    bool set(base::Json& root, base::Json value, std::string* err) const;
    // nullptr when the path does not lead anywhere.
    const base::Json* get(const base::Json& root) const;

    // A JsonSet value: the text itself, or after "json:" the JSON value it spells.
    static std::optional<base::Json> value(const std::string& arg, std::string* err);
    // What JsonGet stores in a variable: strings as they are, numbers with 17 significant digits, null as "",
    // arrays and objects as compact JSON.
    static std::string text(const base::Json& v);
    // Reading a file to edit: an object or an array, duplicate keys allowed (the last one wins).
    static std::optional<base::Json> document(std::string_view text, std::string* err);
    // As JsonSet writes a document: indented by four spaces, ending in a newline.
    static std::string write(const base::Json& doc);

private:
    static bool parsePart(const std::string& p, std::vector<JsonPath::Segment>* out, bool* range);
    // One step down from `from`; nullptr when nothing is there.
    static const base::Json* follow(const base::Json& from, const Segment& segment);

    static void writeIndented(const base::Json& v, int level, std::string* out);
    static bool setAt(base::Json& cur, const std::vector<Segment>& segs, std::size_t i, base::Json& value,
                      std::string* err);
    std::vector<Segment> m_segs;
};

} // namespace updraft::uds
