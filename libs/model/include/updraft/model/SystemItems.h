// +--------------------------------------------------------------------------------------------------+
// | File:        SystemItems.h                                                                       |
// | Description: The settings below `system`, read and checked as a whole.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"
#include "updraft/model/SystemItem.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// The settings below `system`, read and checked as a whole.
class UPDRAFT_MODEL_EXPORT SystemItems
{
public:
    enum class Apply
    {
        Off,
        Watch,
        Keep
    }; // Watch: say what differs and change nothing
    static constexpr std::size_t kMost = 64;             // entries of one list
    static constexpr std::size_t kMostFiles = 48 * 1024; // all of system.files, as JSON
    static constexpr std::size_t kMostId = 60;

    Apply apply = Apply::Off;
    std::vector<SystemItem> items;     // without those that are left alone
    std::vector<std::string> giveBack; // ready-made ones whose value from before comes back

    static std::optional<SystemItems> parse(const base::Json& system,
                                            std::string* why); // the object `system` of an agent.json; null = nothing
    // Whether this can be the value of "system.files" and so on; "" = it can.
    static std::string listProblem(std::string_view path, const base::Json& value);
    static bool lists(std::string_view path); // it is one of the four lists
    static const std::vector<std::string>& systems();
    static bool validName(std::string_view name); // of an entry: 1 to 40 lower-case letters, digits, - and _

    // The rules for single fields, "" = good; forms use them, too.
    static std::string pathProblem(std::string_view system, std::string_view path);
    static std::string serviceProblem(std::string_view name);
    static std::string textProblem(std::string_view text);
    static std::string registryKeyProblem(std::string_view key);
    static std::string registryValueProblem(std::string_view type, std::string_view text);
    static std::string preferenceFileProblem(std::string_view file);
    static std::string preferenceValueProblem(std::string_view type, std::string_view text);
    static std::string wordProblem(std::string_view name); // a value's or key's name

private:
    static bool controls(std::string_view s);
    static bool line(std::string_view s, std::size_t most);
    static bool plainParts(std::string_view path, char sep);
    static std::string takenProblem(const SystemItem& i);
    static std::string registry(const base::Json& o, SystemItem* i);
    static std::string preference(const base::Json& o, SystemItem* i);
    static bool leftAlone(const base::Json& o);

    static std::optional<SystemItem> entry(SystemItem::Kind kind, const std::string& name, const base::Json& o,
                                           std::string* why);
    // The parts of parse(), in this order, into this one; false with a reason.
    static bool refuse(std::string* why, std::string reason);
    bool readReady(const base::Json& o, std::string* why);
    bool readGiveBack(const base::Json& list, std::string* why);
    bool readLists(const base::Json& o, std::string* why);
    bool readEntries(SystemItem::Kind kind, const base::Json& list, std::map<std::string, std::string>* taken,
                     std::string* why);
};

} // namespace updraft
