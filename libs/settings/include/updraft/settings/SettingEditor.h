// +--------------------------------------------------------------------------------------------------+
// | File:        SettingEditor.h                                                                     |
// | Description: One setting being changed, whatever window shows it: which control fits, what is    |
// |              typed so far, and what is wrong with it by the rules of the server and of the       |
// |              agent.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/SettingsSchema.h"
#include "updraft/settings/Export.h"
#include "updraft/settings/SettingPart.h"
#include "updraft/settings/SettingShape.h"

#include <map>
#include <string>
#include <vector>

namespace updraft::settings
{

// One setting being changed, whatever window shows it: which control fits, what is typed so far, and what is wrong with
// it by the rules of the server and of the agent. What the setting has beside the fields here is kept as it is, and
// named.
class UPDRAFT_SETTINGS_EXPORT SettingEditor
{
public:
    using Json = base::Json;
    using Entry = SettingsSchema::Entry;
    enum class Kind
    {
        Options,
        Text,
        Names,
        Parts,
        Secret,
        File
    }; // Secret: one text nobody gets to see; File: a file's content
    enum class State
    {
        Good,
        Open,
        Wrong
    }; // Open: something is not filled in yet

    struct Field
    {
        std::string key;
        std::string label;
        SettingPart::Kind kind;
        std::string text;
        std::string problem;
        std::string hint;
        std::vector<std::string> choices;
        int choice = 0;
        bool set = false;
        bool file = false;
    };

    struct Row
    {
        int id;
        std::string text;
        std::string line;
        State state;
    };

    static constexpr const char* kName = "=name";   // the field for an entry's own name
    static constexpr const char* kValue = "=value"; // and for an entry that is one value

    SettingEditor() = default;
    SettingEditor(const Entry& entry, const Json& now,
                  SettingShape::For whom = SettingShape::For::Agents); // now: LocalSettings::shown

    const Entry* entry() const { return m_entry; }

    const SettingShape* shape() const { return m_shape; }

    Kind kind() const;
    std::string hint() const;

    const std::string& text() const { return m_text; }

    void setText(const std::string& text) { m_text = text; }

    bool isSet() const { return m_set; } // Secret, File: there is one already

    std::string problem() const;                  // of what is typed in the one field
    std::vector<std::string> options() const;     // as the file has them; "On" and "Off" for a flag
    std::vector<std::string> optionWords() const; // as a person reads them

    int option() const { return m_option; } // -1 until one is chosen

    void setOption(int option);

    const std::vector<std::string>& names() const { return m_names; }

    void setNames(std::vector<std::string> names) { m_names = std::move(names); }

    std::string take(std::string_view file); // File: what is in it; why it is not what is needed

    bool listed() const { return m_shape && m_shape->layout != SettingShape::One; }

    std::vector<Row> rows() const;
    std::vector<Field> fields() const; // of the chosen entry

    int chosen() const { return m_at; }

    void choose(int id) { m_at = id; }

    std::string whyNotAdd() const;
    bool add();
    bool remove();
    bool setPart(const std::string& key, const std::string& text); // false: nothing is different
    bool setDay(const std::string& key, const std::string& day, bool on);
    std::string kept() const; // "a, b": what the chosen entry has beside its fields

    std::string whyNot() const; // why it can't be saved as it is
    Json value() const;         // null while something is missing or wrong

private:
    struct Item
    {
        int id;
        std::string name;
        Json value;
        std::map<std::string, std::string> typed;
        Json was;
    }; // typed: as it stands in the fields; was: before anybody typed

    static std::vector<std::string> textsIn(const Json& list);
    void fillItems(const Json& now); // only with a shape

    const Item* current() const;

    Item* current() { return const_cast<Item*>(static_cast<const SettingEditor*>(this)->current()); }

    static std::string typed(const Item& i, const SettingPart& p);

    static bool has(const Item& i, const SettingPart& p) { return !p.has || p.has(i.value); }

    std::string nameProblem(const Item& i) const;
    std::string itemProblem(const Item& i, bool missing) const; // missing: also what is not filled in
    std::string firstItemProblem() const;                       // of all entries, and which one it is
    std::string title(const Item& i) const;
    std::string numberProblem(const std::string& text) const;
    Json built() const;
    Json items() const;

    const Entry* m_entry = nullptr;
    const SettingShape* m_shape = nullptr;
    std::vector<Item> m_items;
    std::vector<std::string> m_names;
    std::string m_text;
    Json m_file;
    int m_at = 0;
    int m_next = 1;
    int m_option = -1;
    bool m_set = false;
    bool m_secret = false;
    SettingShape::For m_whom = SettingShape::For::Agents;
};

} // namespace updraft::settings
