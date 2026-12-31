// +--------------------------------------------------------------------------------------------------+
// | File:        LocalCopy.h                                                                         |
// | Description: A copy of a file on this computer, read for the hash and the size that are the      |
// |              file's identity elsewhere: off the window's thread, one at a time.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/ui_style/BackgroundJob.h"

namespace updraft::fleet_ui
{

// A copy of a file on this computer, read for the hash and the size that are the file's identity elsewhere: off the
// window's thread, one at a time.
class UPDRAFT_FLEET_FORMS_EXPORT LocalCopy : public QObject
{
    Q_OBJECT
public:
    struct Identity
    {
        QString name;
        QString sha;
        qint64 size = 0;
        bool ok = false;
    };

    using Took = std::function<void(const Identity&)>;
    explicit LocalCopy(QObject* parent = nullptr);

    void setPick(std::function<QString()> pick) { m_pick = std::move(pick); }

    QString pick() const { return m_pick(); } // asks which file; "" for none

    bool read(const QString& path, Took took); // `took` is not called when it is stopped; false while one is read

    void stop() { m_job.cancel(); }

    bool reading() const { return m_job.running(); }

    bool stopped() const { return m_job.cancelled(); }

    double progress() const { return m_progress; }

    static QString shaProblem(const QString& typed); // "" while nothing is typed

    static QString unreadable() { return tr("That file could not be read."); }

signals:
    void changed(); // it started, or ended
    void progressed();

private:
    Identity hash(const QString& path); // on the job's thread
    std::function<QString()> m_pick;
    double m_progress = 0;
    ui_style::BackgroundJob m_job; // last: its thread uses the rest
};

} // namespace updraft::fleet_ui
