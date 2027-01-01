// +--------------------------------------------------------------------------------------------------+
// | File:        JoinCodeForm.h                                                                      |
// | Description: A new code for machines to join with: what is asked, and then the code.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/people_ui/Export.h"
#include "updraft/console_core/JoinDesk.h"

#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// A new code for machines to join with: what is asked, and then the code. Its secret half is shown once: it is here
// until the window closes, and in no notice, list or record.
class UPDRAFT_PEOPLE_UI_EXPORT JoinCodeForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by JoiningDesk")
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(QString uses READ uses WRITE setUses NOTIFY changed FINAL)
    Q_PROPERTY(QString days READ days WRITE setDays NOTIFY changed FINAL)
    Q_PROPERTY(bool old READ old WRITE setOld NOTIFY changed FINAL)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString usesProblem READ usesProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString daysProblem READ daysProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotOld READ whyNotOld NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(QString missing READ missing NOTIFY changed FINAL)       // what this computer needs first, "" = nothing
    Q_PROPERTY(QString fixedIn READ fixedIn NOTIFY changed FINAL)       // the section of Settings where that is
    Q_PROPERTY(QString serverNote READ serverNote NOTIFY changed FINAL) // for an old system, "" = all is well
    Q_PROPERTY(QString serverKey READ serverKey NOTIFY changed FINAL)   // where in Keys that is mended
    Q_PROPERTY(QString refused READ refused NOTIFY changed FINAL)
    Q_PROPERTY(QString code READ code NOTIFY changed FINAL)             // "" until there is one
    Q_PROPERTY(QString command READ command NOTIFY changed FINAL)       // for the machine; an old system has none
    Q_PROPERTY(QString farCommand READ farCommand NOTIFY changed FINAL) // the same from another network
    Q_PROPERTY(QString whyNotSave READ whyNotSave NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL) // what came of copying or saving
    Q_PROPERTY(bool noteBad READ noteBad NOTIFY changed FINAL)
public:
    static constexpr int kLongestName = 60;
    static constexpr int kMostMachines = 10000;
    static constexpr int kMostDays = 365;
    explicit JoinCodeForm(JoinDesk* desk, QObject* parent = nullptr);

    void setAskFile(std::function<QString(const QString& suggestion)> ask) { m_askFile = std::move(ask); } // "" = none

    QString name() const { return m_name; }

    void setName(const QString& name) { put(&m_name, name); }

    QString uses() const { return m_old ? QStringLiteral("1") : m_uses; }

    void setUses(const QString& uses) { put(&m_uses, uses); }

    QString days() const { return m_days; }

    void setDays(const QString& days) { put(&m_days, days); }

    bool old() const { return m_old; }

    void setOld(bool old);

    QString nameProblem() const
    {
        return m_name.trimmed().size() > kLongestName ? tr("At most %1 characters.").arg(kLongestName) : QString();
    }

    QString usesProblem() const { return rangeProblem(uses(), kMostMachines); }

    QString daysProblem() const { return rangeProblem(m_days, kMostDays); }

    QString whyNotOld() const
    {
        return m_desk->oldPort() > 0 ? QString() : tr("This server has no way in for them (--old-clients-port)");
    }

    QString missing() const;
    QString fixedIn() const;
    QString whyNot() const;
    QString serverNote() const;

    QString serverKey() const { return QStringLiteral("ask:") + m_desk->unlistedServer(); }

    QString refused() const { return m_refused; }

    QString code() const { return m_code; }

    QString command() const { return m_code.isEmpty() || m_old ? QString() : m_desk->command(m_code); }

    QString farCommand() const { return m_code.isEmpty() || m_old ? QString() : m_desk->farCommand(m_code); }

    QString whyNotSave() const;

    QString note() const { return m_note; }

    bool noteBad() const { return m_noteBad; }

    void begin();
    Q_INVOKABLE void make();

    Q_INVOKABLE void copyCode() { copy(m_code); }

    Q_INVOKABLE void copyCommand() { copy(command()); }

    Q_INVOKABLE void saveFile();
    Q_INVOKABLE void close(); // the code is forgotten

signals:
    void changed();
    void asked();
    void finished();

private:
    static QString rangeProblem(const QString& text, int most);
    void put(QString* field, const QString& text);
    void copy(const QString& text);
    void say(const QString& note, bool bad);
    JoinDesk* m_desk;
    std::function<QString(const QString&)> m_askFile;
    QString m_name;
    QString m_uses;
    QString m_days;
    QString m_refused;
    QString m_code;
    QString m_note;
    bool m_old = false;
    bool m_busy = false;
    bool m_noteBad = false;
    int m_turn = 0; // an answer after closing is dropped
};

} // namespace updraft::fleet_ui
