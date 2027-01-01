// +--------------------------------------------------------------------------------------------------+
// | File:        GotFiles.h                                                                          |
// | Description: What machines sent back for one command: it waits on the fleet server, encrypted,   |
// |              until somebody saves it here.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/file_post/FilePost.h"
#include "updraft/session_ui/Export.h"
#include "updraft/ui_style/BackgroundJob.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <string>
#include <vector>

namespace updraft::fleet_ui
{

class ConsoleCore;

// What machines sent back for one command: it waits on the fleet server, encrypted, until somebody saves it here. Each
// machine gets a folder of its own, and nothing that is there already is replaced.
class UPDRAFT_SESSION_UI_EXPORT GotFiles : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by TransfersDesk")
    Q_PROPERTY(int ready READ ready NOTIFY changed FINAL) // machines whose files are all there
    Q_PROPERTY(bool saving READ saving NOTIFY changed FINAL)
    Q_PROPERTY(double progress READ progress NOTIFY progressed FINAL)
public:
    explicit GotFiles(ConsoleCore* core, QObject* parent = nullptr);

    void of(const QString& command); // "" = none
    void look();                     // what is there now

    int ready() const { return int(m_parcels.size()); }

    bool saving() const { return m_job.running(); }

    double progress() const { return m_progress; }

    void setChoose(std::function<QString()> folder) { m_choose = std::move(folder); } // "": they thought better of it

    Q_INVOKABLE void save();

    Q_INVOKABLE void stop() { m_job.cancel(); }

signals:
    void changed();
    void progressed();

private:
    struct Parcel
    {
        std::string machine;
        std::string name;
        std::string key;
        std::uint64_t size = 0;
    };

    struct Outcome
    {
        int saved = 0;
        QStringList problems; // "Build Mac: …"
    };

    std::vector<Parcel> opened(QStringList* problems) const;
    Outcome take(const file_post::FilePost::Place& place, const std::string& command,
                 const std::vector<Parcel>& parcels, const std::string& folder); // on the job's thread
    void say(const Outcome& outcome, const QString& folder) const;

    ConsoleCore* m_core;
    QString m_command;
    QJsonArray m_parcels;
    std::function<QString()> m_choose;
    double m_progress = 0;
    ui_style::BackgroundJob m_job; // last: its thread uses the rest
};

} // namespace updraft::fleet_ui
