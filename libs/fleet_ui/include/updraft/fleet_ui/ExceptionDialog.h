#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QDateEdit>
#include <QDialog>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>

namespace updraft::fleet_ui {

// "These machines may fail this rule until then, because ...".
class UPDRAFT_FLEET_UI_EXPORT ExceptionDialog : public QDialog {
    Q_OBJECT
public:
    ExceptionDialog(const QString &rule, const QStringList &machines, QWidget *parent = nullptr);
    QJsonObject body() const;   // of PUT /admin/exceptions/<rule>/<machine>
    void accept() override;

    QLineEdit *reason() const { return m_reason; }
    QDateEdit *until() const { return m_until; }
    QLabel *problem() const { return m_problem; }

private:
    QLineEdit *m_reason;
    QDateEdit *m_until;
    QLabel *m_problem;
};

} // namespace updraft::fleet_ui
