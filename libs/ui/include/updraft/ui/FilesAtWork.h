// +--------------------------------------------------------------------------------------------------+
// | File:        FilesAtWork.h                                                                       |
// | Description: What the agent does with files of this computer for people of the fleet: each       |
// |              operation with its bar, and all of them together.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/RowsModel.h"
#include "updraft/ui/Export.h"
#include "updraft/ui/WorkWords.h"

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace updraft::ui
{

class QtAgentClient;

// What the agent does with files of this computer for people of the fleet: each operation with its bar, and all of them
// together. Apart from the updates, which are about software.
class UPDRAFT_UI_EXPORT FilesAtWork : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AgentDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL)
    Q_PROPERTY(int count READ count NOTIFY changed FINAL)
    Q_PROPERTY(double progress READ progress NOTIFY changed FINAL) // of all of them, -1 = not known
    Q_PROPERTY(QString summary READ summary NOTIFY changed FINAL)
    Q_PROPERTY(QString question READ question NOTIFY asked FINAL)
    Q_PROPERTY(QString consequence READ consequence NOTIFY asked FINAL)
public:
    explicit FilesAtWork(QtAgentClient* agent, QObject* parent = nullptr);

    quick_style::RowsModel* rows() { return &m_rows; }

    int count() const { return m_all.count; }

    double progress() const { return m_all.progress; }

    QString summary() const;
    QString question() const;

    QString consequence() const { return WorkWords::stopConsequence(m_stopping); }

    Q_INVOKABLE void pause(const QString& key) { control(QStringLiteral("pause"), key); }

    Q_INVOKABLE void resume(const QString& key) { control(QStringLiteral("resume"), key); }

    Q_INVOKABLE void askToStop(const QString& key);
    Q_INVOKABLE void stop(); // the one that was asked about

signals:
    void changed();
    void asked();

private:
    void refresh();
    QJsonObject find(const QString& key) const;
    void control(const QString& op, const QString& key);

    QtAgentClient* m_agent;
    quick_style::RowsModel m_rows;
    WorkWords::Files m_all;
    QJsonObject m_stopping;
};

} // namespace updraft::ui
