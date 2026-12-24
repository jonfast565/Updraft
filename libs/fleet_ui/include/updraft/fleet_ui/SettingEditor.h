#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/model/SettingsSchema.h"

#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QString>

#include <functional>
#include <optional>

namespace updraft::fleet_ui {

// What a setting of SettingsSchema is called on the screen.
class UPDRAFT_FLEET_UI_EXPORT SettingName {
public:
    struct Words { QString section, name; };
    static Words of(const std::string &path);                                       // empty words = nobody gave it a name yet (a test looks)
    static QString value(const SettingsSchema::Entry &e, const base::Json &v);      // "On", "30 min", "" = not set
};

// One setting's value: a field that fits its type, checked as the machine will check it.
class UPDRAFT_FLEET_UI_EXPORT SettingDialog : public QDialog {
    Q_OBJECT
public:
    SettingDialog(const SettingsSchema::Entry &entry, const base::Json &now, const QString &where, QWidget *parent = nullptr);
    std::optional<base::Json> value(QString *why) const;       // what is in the field
    QWidget *field() const { return m_field; }
    QPushButton *okButton() const { return m_ok; }
    QLabel *problem() const { return m_problem; }

private:
    void buildFlag(const base::Json &now);
    void buildNumber(const base::Json &now);
    void buildChoice(const base::Json &now);
    void buildText(const base::Json &now);
    void buildTexts(const base::Json &now);
    void buildObject(const base::Json &now);

    const SettingsSchema::Entry &m_entry;
    QString m_name;
    QWidget *m_field = nullptr;
    std::function<std::optional<base::Json>(QString *why)> m_read;
    QPushButton *m_ok;
    QLabel *m_problem;
};

} // namespace updraft::fleet_ui
