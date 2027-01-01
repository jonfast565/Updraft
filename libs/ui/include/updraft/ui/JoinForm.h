// +--------------------------------------------------------------------------------------------------+
// | File:        JoinForm.h                                                                          |
// | Description: This computer becomes a machine of a fleet: its server, the fleet's root            |
// |              certificate, whose fingerprint a person compares, and a code.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Url.h"
#include "updraft/ui/AgentHelper.h"
#include "updraft/ui/Export.h"

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <functional>

namespace updraft::ui
{

// This computer becomes a machine of a fleet: its server, the fleet's root certificate, whose fingerprint a person
// compares, and a code. The settings file the console saves for a code has all three. On the server's own network the
// code is enough.
class UPDRAFT_UI_EXPORT JoinForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SettingsDesk")
    Q_PROPERTY(QString server READ server WRITE setServer NOTIFY changed FINAL)
    Q_PROPERTY(QString serverProblem READ serverProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString code READ code WRITE setCode NOTIFY changed FINAL)
    Q_PROPERTY(QString codeProblem READ codeProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString root READ root NOTIFY changed FINAL) // its fingerprint, in groups; "" = none chosen
    Q_PROPERTY(QString rootProblem READ rootProblem NOTIFY changed FINAL)
    Q_PROPERTY(bool compared READ compared WRITE setCompared NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(QString refused READ refused NOTIFY changed FINAL)
    Q_PROPERTY(bool asksFirst READ asksFirst NOTIFY changed FINAL) // an administrator is asked for
public:
    using Pick = std::function<QString()>;
    explicit JoinForm(QObject* parent = nullptr);

    void setPick(Pick pick) { m_pick = std::move(pick); } // tests

    void setRun(AgentHelper::Run run) { m_run = std::move(run); } // tests

    // Which agent; `config`: its file, "" = where one is by itself.
    void about(const std::string& program, const std::string& config, bool everybody);

    QString server() const { return m_server; }

    void setServer(const QString& s);
    QString serverProblem() const;

    QString code() const { return m_code; }

    void setCode(const QString& s);
    QString codeProblem() const;

    QString root() const { return m_print; }

    QString rootProblem() const { return m_rootProblem; }

    bool compared() const { return m_compared; }

    void setCompared(bool on);
    QString whyNot() const;

    QString refused() const { return m_refused; }

    bool asksFirst() const { return m_everybody; }

    Q_INVOKABLE void begin();
    Q_INVOKABLE void choose(); // the certificate, or the console's settings file
    Q_INVOKABLE void send();

signals:
    void changed();
    void asked();
    void joined(const QString& text);

private:
    static bool here(const base::Url& u);

    void take(const std::string& text);
    void put(QString* field, const QString& text);
    bool byCode() const; // nothing else is given: the agent looks for the server, and the code says which root is meant
    std::string request() const;
    Pick m_pick;
    AgentHelper::Run m_run = &AgentHelper::run;
    std::string m_program;
    std::string m_config;
    std::string m_pem;
    QString m_server;
    QString m_code;
    QString m_print;
    QString m_rootProblem;
    QString m_refused;
    bool m_everybody = true;
    bool m_compared = false;
    bool m_busy = false;
};

} // namespace updraft::ui
