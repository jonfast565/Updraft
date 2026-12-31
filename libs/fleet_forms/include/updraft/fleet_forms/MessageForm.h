// +--------------------------------------------------------------------------------------------------+
// | File:        MessageForm.h                                                                       |
// | Description: A message for the people at the machines.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/SendForm.h"

#include <QString>

namespace updraft::fleet_ui
{

// A message for the people at the machines.
class UPDRAFT_FLEET_FORMS_EXPORT MessageForm : public SendForm
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SendDesk")
    Q_PROPERTY(QString title READ title WRITE setTitle NOTIFY changed FINAL)
    Q_PROPERTY(QString titleProblem READ titleProblem NOTIFY changed FINAL) // once something is typed
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed FINAL)
    Q_PROPERTY(QString textProblem READ textProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString room READ room NOTIFY changed FINAL) // "480 characters left"
    Q_PROPERTY(bool urgent READ urgent WRITE setUrgent NOTIFY changed FINAL)
public:
    using SendForm::SendForm;
    void begin() override;
    QString problem() const override;
    QString sentence() const override;
    QString takenBy() const override;
    BuiltCommand build(const Order& o) const override;

    QString title() const { return m_title; }

    void setTitle(const QString& t);
    QString titleProblem() const;

    QString text() const { return m_text; }

    void setText(const QString& t);
    QString textProblem() const;
    QString room() const;

    bool urgent() const { return m_urgent; }

    void setUrgent(bool on);

private:
    QString m_title;
    QString m_text;
    bool m_urgent = false;
};

} // namespace updraft::fleet_ui
