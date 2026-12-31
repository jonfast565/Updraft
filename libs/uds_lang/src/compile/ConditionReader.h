// +--------------------------------------------------------------------------------------------------+
// | File:        ConditionReader.h                                                                   |
// | Description: The conditions of ${If} and ${While}.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../Cond.h"
#include "LineReader.h"
#include "updraft/base/Json.h"

#include <cstddef>
#include <initializer_list>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace updraft::uds
{

// The conditions of ${If} and ${While}. What is known while compiling is folded to a constant.
class ConditionReader : public LineReader
{
public:
    explicit ConditionReader(ScriptUnit& unit)
        : LineReader(unit)
    {}

    std::optional<Cond> read(const Line& l, const Words& toks, std::size_t from);

    static base::Json object(std::initializer_list<std::pair<const char*, base::Json>> entries);
    static std::optional<std::string> braced(const std::string& s);

private:
    static base::Json constJson(bool v) { return object({ { "k", "const" }, { "v", v } }); }

    std::optional<Cond> parseAll(const Line& l, const std::vector<Words>& atoms); // joined by &&
    static Cond foldList(const char* kind, const std::vector<Cond>& terms);
    std::optional<Cond> parseAtom(const Line& l, Words t);
    std::optional<Cond> predicate(const Line& l, const Words& t, const std::string& n);
    // value OP value; folded to a constant when both sides are literal
    std::optional<Cond> comparison(const Line& l, const Words& t);
};

} // namespace updraft::uds
