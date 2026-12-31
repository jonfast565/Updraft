// +--------------------------------------------------------------------------------------------------+
// | File:        RuleFix.h                                                                           |
// | Description: What puts a machine right that fails a rule: a script, or something done with       |
// |              packages.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/code_edit/ScriptDocument.h"
#include "updraft/code_edit/ScriptText.h"
#include "updraft/quick_style/PickModel.h"
#include "updraft/rule_lang/Packages.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <optional>

namespace updraft::fleet_ui
{

// What puts a machine right that fails a rule: a script, or something done with packages.
class RuleFix
{
public:
    RuleFix();

    void load(const QJsonObject& fix); // empty: none
    void setMachines(const QJsonArray& machines);

    QJsonObject object() const; // empty: none
    QString problem() const;

    static QStringList all(); // the languages of scripts, then what can be done with packages

    int chosen() const { return m_fix; }

    bool choose(int fix); // false: that can't be
    QString language() const;
    bool takesNames() const;
    QString hint() const; // what no name means

    bool kept() const { return !m_kept.isEmpty(); }

    quick_style::PickModel& packages() { return m_packages; }

    QByteArray script() const { return m_script; }

    void show(code_edit::ScriptDocument* in) const;
    bool read(code_edit::ScriptDocument* from); // false: its text is the same

private:
    static int languages();
    static int placeOf(fleet::Packages::Op op); // among the fixes, 0 for none
    std::optional<fleet::Packages::Op> packageOp() const;
    void offerPackages();

    QJsonArray m_machines;
    QJsonObject m_kept; // one that can't be edited here
    QString m_keptWhy;
    QByteArray m_script;
    code_edit::ScriptText::Eol m_eol = code_edit::ScriptText::Eol::Lf;
    quick_style::PickModel m_packages;
    int m_fix = 0;
};

} // namespace updraft::fleet_ui
