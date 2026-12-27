// +--------------------------------------------------------------------------------------------------+
// | File:        ActivityLog.h                                                                       |
// | Description: Every step, DetailPrint line and the outcome, as "HH:mm:ss text" and without the    |
// |              license key: what is shown, copied and saved.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup/SetupSession.h"
#include "updraft/setup_ui/Export.h"

#include <QAbstractListModel>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <functional>

namespace updraft::setup_ui
{

// Every step, DetailPrint line and the outcome, as "HH:mm:ss text" and without the license key: what is shown, copied
// and saved.
class UPDRAFT_SETUP_UI_EXPORT ActivityLog : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SetupWizard")
    Q_PROPERTY(bool hasFile READ hasFile CONSTANT FINAL) // --log FILE
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged FINAL)
public:
    enum Role
    {
        LineRole = Qt::UserRole + 1,
        ToneRole
    };

    explicit ActivityLog(const setup::SetupSession& session, QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : int(m_lines.size()); }

    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void add(const QString& line);

    QStringList lines() const { return m_lines; }

    QString file() const { return QString::fromStdString(m_session.options().logFile); }

    bool hasFile() const { return !file().isEmpty(); }

    QString problem() const { return m_problem; }

    bool saveTo(const QString& path) const;

    Q_INVOKABLE void copy() const;
    Q_INVOKABLE void save(); // asks where
    Q_INVOKABLE void openFolder() const;
    std::function<QString()> pickPath; // replaceable, so a test needs no file dialog

signals:
    void problemChanged();

private:
    static int toneOf(const QString& stamped);
    const setup::SetupSession& m_session;
    QStringList m_lines;
    QString m_problem;
};

} // namespace updraft::setup_ui
