// +--------------------------------------------------------------------------------------------------+
// | File:        GitHubTokenForm.h                                                                   |
// | Description: The token the fleet server reads releases on GitHub with.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/people_ui/Export.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/SureQuestion.h"

#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// The token the fleet server reads releases on GitHub with. It comes in with save(), goes to the server, and is never
// kept here or shown again.
class UPDRAFT_PEOPLE_UI_EXPORT GitHubTokenForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by KeysDesk")
    Q_PROPERTY(bool there READ there NOTIFY changed FINAL)
    Q_PROPERTY(QString line READ line NOTIFY changed FINAL)     // whether there is one, "" = signed out
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL) // it can't be changed
    Q_PROPERTY(QString refused READ refused NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
public:
    explicit GitHubTokenForm(ConsoleCore* core, QObject* parent = nullptr);

    void setAsk(SureQuestion::Ask ask) { m_ask = std::move(ask); }

    void load(); // the section is open
    void empty();

    bool there() const { return m_there; }

    QString line() const;
    QString whyNot() const;

    QString refused() const { return m_refused; }

    bool busy() const { return m_busy; }

    Q_INVOKABLE QString problem(const QString& token) const; // "" also for none yet
    Q_INVOKABLE void begin();
    Q_INVOKABLE void save(const QString& token);
    Q_INVOKABLE void remove(); // asks first

signals:
    void changed();
    void asked();
    void finished();

private:
    void put(const QString& token);

    ConsoleCore* m_core;
    SureQuestion::Ask m_ask;
    QString m_refused;
    QString m_trouble; // why it isn't known
    bool m_known = false;
    bool m_there = false;
    bool m_busy = false;
};

} // namespace updraft::fleet_ui
