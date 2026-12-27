// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptPage.h                                                                        |
// | Description: A `Page custom` of the script.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/KeyCheck.h"
#include "updraft/setup_ui/ScriptField.h"
#include "updraft/setup_ui/SetupPage.h"

#include <QQmlListProperty>
#include <QTimer>

#include <memory>

namespace updraft::setup_ui
{

// A `Page custom` of the script. Its answers go to the session; its /validate function and the license server have a
// say.
class UPDRAFT_SETUP_UI_EXPORT ScriptPage : public SetupPage
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SetupWizard")
    Q_PROPERTY(QQmlListProperty<updraft::setup_ui::ScriptField> fields READ list CONSTANT FINAL)
    Q_PROPERTY(bool checking READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString status READ status NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL) // of the page, not of one field
    Q_PROPERTY(bool mayRetry READ mayRetry NOTIFY changed FINAL)
public:
    using Pick = std::function<QString(const QString& from)>;
    ScriptPage(setup::SetupSession& session, const uds::PageIR& page, ActivityLog* log, const Pick& pick,
               QObject* parent);
    QString title() const override;
    QString why() const override;

    bool busy() const override { return m_key && m_key->running(); }

    void enter() override;
    bool leave() override;

    ScriptField* field(const QString& var) const;

    QQmlListProperty<ScriptField> list() { return { this, &m_fields }; }

    QString status() const
    {
        return m_key && !busy() ? m_key->status() : QString();
    } // while it is checked, why() says so

    QString problem() const { return m_problem.isEmpty() && m_key ? m_key->problem() : m_problem; }

    bool mayRetry() const { return m_key && m_key->mayRetry(); }

    Q_INVOKABLE void browse(updraft::setup_ui::ScriptField* field);

private:
    QString fault() const;
    bool applies(const ScriptField& f) const;
    void show(); // the fields that apply
    void edited();
    bool accepted(); // by the script's own function
    void lock(bool locked);
    setup::SetupSession& m_session;
    const uds::PageIR m_page;
    const Pick& m_pick;
    QList<ScriptField*> m_fields;
    std::unique_ptr<KeyCheck> m_key;
    QTimer m_pause; // the function runs once the typing has stopped
    QString m_problem;
};

} // namespace updraft::setup_ui
