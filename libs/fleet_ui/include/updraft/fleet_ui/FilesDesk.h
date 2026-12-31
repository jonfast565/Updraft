// +--------------------------------------------------------------------------------------------------+
// | File:        FilesDesk.h                                                                         |
// | Description: Saves what a machine sent back: with which key it opens, and where the archive      |
// |              goes.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/CollectedFiles.h"
#include "updraft/fleet_forms/OutputFeed.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/packager_ui/KeyModel.h"

#include <QQuickPaintedItem>
#include <QString>

#include <functional>

namespace updraft::fleet_ui
{

// Saves what a machine sent back: with which key it opens, and where the archive goes. For every role: who has no key
// that approved it can't open it.
class UPDRAFT_FLEET_UI_EXPORT FilesDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY changed FINAL)
    Q_PROPERTY(QString pathProblem READ pathProblem NOTIFY changed FINAL)
    Q_PROPERTY(updraft::packager_ui::KeyModel* key READ key CONSTANT FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(QString doubt READ doubt NOTIFY changed FINAL)     // nobody can tell yet that they are from that machine
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL) // why it did not open or could not be saved
    Q_PROPERTY(bool hasPictures READ hasPictures NOTIFY changed FINAL)  // VM screens, to look at without saving
    Q_PROPERTY(QStringList pictures READ pictures NOTIFY changed FINAL) // the VMs, once they are shown
    Q_PROPERTY(int picture READ picture WRITE setPicture NOTIFY changed FINAL)
    Q_PROPERTY(QImage image READ image NOTIFY changed FINAL)
public:
    explicit FilesDesk(QObject* parent = nullptr);
    void ask(const CollectedFiles& files, bool pictures);

    void askFor(const OutputFeed& feed) { ask(feed.files(), feed.hasPictures()); }

    void setAskPath(std::function<QString(const QString& now)> ask) { m_askPath = std::move(ask); }

    QString path() const { return m_path; }

    void setPath(const QString& path);
    QString pathProblem() const;

    packager_ui::KeyModel* key() { return &m_key; }

    QString whyNot() const;

    QString doubt() const
    {
        return m_files.machineKeys.empty() && !m_files.sealed.isEmpty()
                   ? tr("Nobody has vouched for this machine, so it may not have sent these.")
                   : QString();
    }

    QString problem() const { return m_problem; }

    bool hasPictures() const { return m_hasPictures; }

    QStringList pictures() const;

    int picture() const { return m_picture; }

    void setPicture(int i);

    QImage image() const { return m_pictures.value(m_picture).second; }

    Q_INVOKABLE void choosePath();
    Q_INVOKABLE void showPictures();
    Q_INVOKABLE void save();
    Q_INVOKABLE void close(); // nothing of it stays in memory

signals:
    void changed();
    void asked();
    void finished();
    void saved(const QString& path);

private:
    std::optional<bundle::BundleReader::Bundle> opened();
    void say(const QString& problem);
    CollectedFiles m_files;
    CollectedFiles::Pictures m_pictures;
    packager_ui::KeyModel m_key;
    QString m_path;
    QString m_problem;
    bool m_hasPictures = false;
    int m_picture = 0;
    std::function<QString(const QString& now)> m_askPath;
};

} // namespace updraft::fleet_ui
