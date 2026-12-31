// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsSchema.h                                                                    |
// | Description: The settings of a machine that the fleet decides, by their names in agent.json      |
// |              ("scripts.enabled").                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// The settings of a machine that the fleet decides, by their names in agent.json ("scripts.enabled"). This table is the
// only place that says which there are, what they may hold, and whose signature each one needs. What is not in it stays
// in the machine's own file.
class UPDRAFT_MODEL_EXPORT SettingsSchema
{
public:
    enum class Part
    {
        Everyday, // the fleet server may sign it (right `settings`)
        // it names a program, a path or where software comes from, so it could run code: a person signs
        // (`protected-settings`)
        Protected,
        // which packages of the catalogue are put on it: whoever signs the catalogue (`software`). No agent.json holds
        // these
        Software
    };
    enum class Type
    {
        Flag,
        Number,
        Choice,
        Text,
        Texts,
        Object
    };

    struct Entry
    {
        const char* path;
        Part part;
        Type type;
        // Number: its limits; Text: at most this many characters
        std::int64_t least = 0;
        std::int64_t most = 0;
        std::vector<std::string> choices = {}; // Choice, and Texts when only certain words may be in it
        bool byName = false;                   // Object: layers are laid over each other entry by entry, not as a whole
    };

    static const std::vector<Entry>& entries();
    static const Entry* find(std::string_view path);
    static const char* partName(Part part); // "everyday", "protected", "software"
    static const std::vector<Part>& parts();

    // Why these can't be the settings of that part, "" = they can. `settings` is a piece of an agent.json.
    static std::string problem(const base::Json& settings, Part part);
    static std::string valueProblem(const Entry& entry, const base::Json& value);
    // The entries that `settings` has a value for.
    static std::vector<const Entry*> in(const base::Json& settings);

    static base::Json at(const base::Json& settings, std::string_view path);        // null = not there
    static void set(base::Json* settings, std::string_view path, base::Json value); // null takes it out
    // `over` wins, setting by setting. What `locks` covers stays as it is in `under`.
    static base::Json overlay(const base::Json& under, const base::Json& over,
                              const std::vector<std::string>& locks = {});

    // A lock names a setting or a group of them ("scripts", "report.telemetry"), "*" all of them.
    static bool validLock(std::string_view lock);
    static bool locked(std::string_view path, const std::vector<std::string>& locks);

private:
    static std::vector<std::string> packageManagers();

    static std::string walk(const base::Json& settings, const std::string& before,
                            const std::function<std::string(const SettingsSchema::Entry&, const base::Json&)>& each);
    static base::Json byName(const base::Json& below, base::Json value); // laid over it entry by entry
};

} // namespace updraft
