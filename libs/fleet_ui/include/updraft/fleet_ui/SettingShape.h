#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/model/SettingsSchema.h"

#include <QStringList>

#include <functional>
#include <vector>

namespace updraft::fleet_ui {

// One field of a setting that has parts of its own. What a person reads and types is text; `write` puts it into the part of the JSON
// it stands for, and says what is wrong with it.
struct UPDRAFT_FLEET_UI_EXPORT SettingPart {
    enum Kind { Text, Number, Choice, Days, Lines };
    using Json = base::Json;
    QString key, label;                                         // key: "serve.port", or "" when the entry is the value itself
    Kind kind = Text;
    QString hint;
    QStringList choices;                                        // Choice: what is read; the first one is what it is without a value
    std::vector<Json> values;                                   // and what each stands for
    std::int64_t least = 0, most = 0;                           // Number
    std::function<QString(const QString &)> check;              // of what was typed, or of one line of it
    bool needed = false;
    // For a choice that changes more than one member (which kind of product), and for a part only some entries have.
    std::function<int(const Json &)> which;
    std::function<void(Json *, int)> pick;
    std::function<bool(const Json &)> has;

    QString read(const Json &entry) const;
    QString problem(const QString &text) const;                 // "" also for what is not filled in yet
    void write(Json *entry, const QString &text) const;         // nothing for text that is wrong; empty text takes it out
};

// How a setting of the type Object is filled in: one set of fields, a list of entries, or entries by name. The checks are the parsers'
// own where the console may use them; what only the agent reads is checked by the same rules here (a test compares the two).
struct UPDRAFT_FLEET_UI_EXPORT SettingShape {
    using Json = base::Json;
    enum Layout { One, List, Named };
    Layout layout = One;
    QString entry;                                              // what one of them is called
    std::vector<SettingPart> parts;
    int most = 0;                                               // entries
    std::function<QString(const QString &)> nameProblem;        // Named
    std::function<QString(const Json &)> problem;               // of the whole setting
    std::function<QString(const Json &)> words;                 // of one entry: "Mon, Tue, 22:00 to 05:00"
    Json fresh = Json::Object{};                                // a new entry

    static const SettingShape *of(const std::string &path);     // null: it has no parts
    static QStringList paths();
    QString summary(const Json &value) const;                   // of the whole setting, in one line
};

// What the agent will not take, although the server would: a relative path, an address with a password in it.
class UPDRAFT_FLEET_UI_EXPORT SettingCheck {
public:
    static QString value(const std::string &path, const base::Json &v);
    static QString text(const std::string &path, const QString &one);      // one text, or one of several
    static QStringList known(const SettingsSchema::Entry &e);              // the words a list may have, or usually has
    static QString hint(const std::string &path);
    static bool absolute(const QString &path);                             // on any system: the machine may be another one
};

} // namespace updraft::fleet_ui
