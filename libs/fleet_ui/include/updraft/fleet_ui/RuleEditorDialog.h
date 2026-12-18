#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QComboBox>
#include <QDialog>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>

namespace updraft::fleet_ui {

// A compliance rule as a form: "<fact> <operator> <value>", optionally for one host group. The same validation the
// server applies (RuleParser) runs before the dialog accepts, so a rule that closes the dialog is a rule that saves.
class UPDRAFT_FLEET_UI_EXPORT RuleEditorDialog : public QDialog {
    Q_OBJECT
public:
    explicit RuleEditorDialog(const QStringList &hostGroups, QWidget *parent = nullptr);
    void setRule(const QJsonObject &rule);
    QJsonObject rule() const { return m_rule; }          // valid once accepted
    static QJsonObject compose(const QString &id, const QString &title, const QString &fact, const QString &op, const QString &value, const QString &group);

    QLineEdit *idEdit() const { return m_id; }
    QLineEdit *titleEdit() const { return m_title; }
    QLineEdit *factEdit() const { return m_fact; }
    QComboBox *opBox() const { return m_op; }
    QLineEdit *valueEdit() const { return m_value; }
    QComboBox *groupBox() const { return m_group; }
    QLabel *problem() const { return m_problem; }

protected:
    void done(int r) override;

private:
    void refresh();
    QLineEdit *m_id, *m_title, *m_fact, *m_value;
    QComboBox *m_op, *m_group;
    QLabel *m_problem, *m_valueLabel;
    QJsonObject m_rule;
};

} // namespace updraft::fleet_ui
