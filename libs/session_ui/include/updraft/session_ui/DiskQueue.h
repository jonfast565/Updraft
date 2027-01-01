// +--------------------------------------------------------------------------------------------------+
// | File:        DiskQueue.h                                                                         |
// | Description: The operations with files of one machine, whoever asked for them: what runs, what   |
// |              waits and what came of the others.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Listed.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/session_ui/Export.h"

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <map>
#include <vector>

namespace updraft::fleet_ui
{

// The operations with files of one machine, whoever asked for them: what runs, what waits and what came of the others.
class UPDRAFT_SESSION_UI_EXPORT DiskQueue : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by DiskDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL)
    Q_PROPERTY(QString summary READ summary NOTIFY changed FINAL)  // "2 running, 14 waiting"
    Q_PROPERTY(double progress READ progress NOTIFY changed FINAL) // over all that are not over; -1: none
    Q_PROPERTY(bool empty READ empty NOTIFY changed FINAL)
public:
    // What only this computer knows of one: what went wrong here, and where its files are.
    struct Here
    {
        QString problem;
        QStringList places;
    };

    using Ask = std::function<Here(const files::Listed&)>;

    explicit DiskQueue(QObject* parent = nullptr);

    RowsModel* rows() { return &m_rows; }

    QString summary() const;
    double progress() const;

    bool empty() const { return m_all.empty(); }

    void setHere(Ask ask) { m_here = std::move(ask); }

    void setMayAlter(bool all);                                                        // else only one's own
    std::vector<files::Listed> told(const std::vector<files::Listed>& rows, bool all); // those that are over since
    void clear();
    const files::Listed* find(const QString& key) const;
    int travelling() const; // of one's own, that need this computer

signals:
    void changed();

private:
    QVariantMap row(const files::Listed& one) const;
    void show();

    std::map<std::uint64_t, files::Listed> m_all;
    RowsModel m_rows;
    Ask m_here;
    bool m_mayAlter = false;
};

} // namespace updraft::fleet_ui
