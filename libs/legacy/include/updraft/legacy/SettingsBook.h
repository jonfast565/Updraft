// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsBook.h                                                                      |
// | Description: The settings window of the small clients: a list, and below it one field for the    |
// |              chosen line, with a few buttons.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Paths.h"
#include "updraft/settings/SettingDrafts.h"
#include "updraft/settings/SettingEditor.h"
#include "updraft/stuffit/Charset.h"

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::legacy
{

// The settings window of the small clients: a list, and below it one field for the chosen line, with a few buttons. A
// setting that has parts opens as a list of its own in the same place. Each system draws this with its own controls and
// asks here what is in them. Texts that go out are in the characters of the window, and those that come in are taken
// for them.
class UPDRAFT_LEGACY_EXPORT SettingsBook
{
public:
    enum class Control
    {
        Nothing,
        Check,
        Choice,
        Text
    };
    enum class Do
    {
        Open,
        Choose,
        Default,
        Keep,
        GiveBack,
        Add,
        Remove,
        Done,
        Cancel,
        Save,
        Discard,
        Join
    };

    struct Line
    {
        std::string name;
        std::string value;
        std::string from;
    }; // from: who decided it; "" below the first list

    struct Field
    {
        Control control = Control::Nothing;
        std::string label;
        bool on = false;
        std::vector<std::string> choices;
        int choice = -1;
        std::string text;
        bool secret = false;
        bool can = true;
    };

    struct Button
    {
        Do what;
        std::string title;
        bool can = true;
    };

    static constexpr int kMostButtons = 3; // in each of the two rows

    explicit SettingsBook(Charset::Name charset)
        : m_charset(charset)
    {}

    void asks(bool password) { m_asks = password; } // saving asks for an administrator's

    void onlyLooks(std::string why)
    {
        m_onlyLooks = std::move(why);
    } // this person can't change anything; "" = they can

    void know(const std::string& path, std::vector<std::string> names)
    {
        m_known[path] = std::move(names);
    } // what this computer has to choose from

    void read(std::string_view shown); // OwnFile::kShown; what was changed stays

    std::string title() const; // where one is: "Products: fix"

    bool first() const { return m_level == Level::Settings; } // the list of all settings

    std::vector<std::string> views() const; // what the first list can show: all, some, or one section

    int view() const { return m_view; }

    void setView(int view);
    std::vector<Line> lines() const;

    int chosen() const { return m_row; } // -1: there is none

    void choose(int row);
    Field field() const;                 // of the chosen line
    std::string about() const;           // what there is to know about it, or what is wrong
    bool wrong() const;                  // about() is a problem
    std::vector<Button> buttons() const; // of the chosen line
    std::vector<Button> foot() const;    // of the window

    void check(bool on);
    void pick(int choice);
    void type(const std::string& text);
    void press(Do what); // all but Save, Join and Choose (a folder, to `type`), which the window does

    int waiting() const { return int(m_drafts.count()); }

    std::string changes() const { return m_drafts.edit().dump(); } // for `settings FILE SHA256`: private

    void busy(bool saving) { m_busy = saving; }

    void ended(int code, std::string_view status); // the client did, after `settings` or `join`; status.ini
    void failed(const std::string& why);           // it could not even start

    // The settings file of a fleet, chosen in the window: what is wrong with it, or the question to ask first.
    struct Joining
    {
        std::string problem;
        std::string question;
    };

    Joining joining(std::string_view file) const;

private:
    using Json = base::Json;
    using Row = settings::SettingRow;
    using Editor = settings::SettingEditor;
    enum class Level
    {
        Settings,
        Entries,
        Fields,
        Ticks
    };

    struct Tick
    {
        std::string name;
        bool on = false;
    };

    static std::string dayName(const std::string& day);

    std::string out(std::string_view utf8) const { return Charset::display(utf8, m_charset); }

    std::string in(std::string_view typed) const { return Charset::toUtf8(typed, m_charset); }

    std::vector<const Row*> rows() const;
    void addRows(const std::string& section, std::vector<const Row*>* all) const; // those that fit
    const Row* row() const;
    bool fits(const Row& r) const;
    Line line(const Row& r) const;
    static bool fine(const Row& r);
    static std::string textOf(const Editor::Field& field); // as the list shows it
    Field settingField() const;
    std::string entryTitle() const; // what title() ends with below a list
    std::string value(const Row& r, const Json& v) const;
    std::string whyNot(const Row& r) const;
    std::string aboutRow(const Row& r) const;
    std::string checkText(const std::string& text) const; // of the one field of the first list
    std::string tickProblem() const;
    std::string partProblem(const std::string& name) const;
    void again(); // the editor of the chosen row
    void open();
    void openTicks(const std::string& part);
    void addNames();
    void addTicks(const Editor::Field& field);
    void takeTicks();
    void add();
    void remove();
    void done();
    void close();

    bool another() const { return m_row == int(m_ticks.size()); } // the line for a name that isn't there yet

    bool fixedNames() const;
    std::string kindOf() const;

    std::vector<Editor::Field> fields() const { return m_editor.fields(); }

    const SettingsSchema::Entry* entry() const { return m_editor.entry(); }

    Charset::Name m_charset;
    settings::SettingDrafts m_drafts;
    std::map<std::string, std::vector<std::string>> m_known;
    std::string m_root;
    std::string m_problem;
    std::string m_said;
    std::string m_onlyLooks;
    Paths m_paths
    {
        Paths::Style::Posix
    };
    // m_bad: what is typed can't be used
    bool m_https = false;
    bool m_fleet = false;
    bool m_asks = false;
    bool m_busy = false;
    bool m_bad = false;
    // m_top: the row of the first list, while another is open
    int m_view = 0;
    int m_row = -1;
    int m_top = -1;
    Level m_level = Level::Settings;
    Editor m_editor;
    // Ticks: which part's, "" = the setting's own; and the new name
    std::string m_part;
    std::string m_new;
    std::vector<Tick> m_ticks;
};

} // namespace updraft::legacy
