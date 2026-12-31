// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptNames.h                                                                       |
// | Description: What the scripts were called that this computer sent, by command id.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"

#include <QJsonObject>
#include <QList>
#include <QString>

namespace updraft::fleet_ui
{

// What the scripts were called that this computer sent, by command id. A file's name can say something about people and
// customers: it stays here, readable only by its owner, and the fleet server is never told.
class UPDRAFT_CONSOLE_CORE_EXPORT ScriptNames
{
public:
    static constexpr int kMost = 500;
    static constexpr int kLongest = 80;
    void keepIn(const QString& file); // without a file they last as long as the console
    void remember(const QString& command, const QString& name);
    QString of(const QString& command) const; // "" for one that was sent from elsewhere
    QString
    describe(const QJsonObject& command) const; // "Script: cleanup.sh", and any other command as SentCommand has it
    QString describeJob(const QJsonObject& job) const;

private:
    struct Entry
    {
        QString command;
        QString name;
    };

    static QString cleaned(const QString& name);
    QString named(const QJsonObject& one, const QString& command) const;
    void read();
    void write() const;
    QString m_file;
    QList<Entry> m_entries; // oldest first
};

} // namespace updraft::fleet_ui
