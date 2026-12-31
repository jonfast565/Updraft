// +--------------------------------------------------------------------------------------------------+
// | File:        HowLong.h                                                                           |
// | Description: For how long somebody is an administrator: one of the usual lengths, any other      |
// |              number of minutes, or for good.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"

#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <optional>
#include <vector>

namespace updraft::fleet_ui
{

// For how long somebody is an administrator: one of the usual lengths, any other number of minutes, or for good.
class UPDRAFT_CONSOLE_CORE_EXPORT HowLong : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by the form it is in")
    Q_PROPERTY(QStringList names READ names CONSTANT FINAL)
    Q_PROPERTY(int chosen READ chosen WRITE setChosen NOTIFY changed FINAL)
    Q_PROPERTY(bool typing READ typing NOTIFY changed FINAL)
    Q_PROPERTY(QString minutes READ minutes WRITE setMinutes NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
    Q_PROPERTY(QString hint READ hint NOTIFY changed FINAL) // what a longer time needs
public:
    enum class Ends
    {
        Always,
        OrNever
    }; // whether "For good" is among them
    explicit HowLong(Ends ends, QObject* parent = nullptr);
    QStringList names() const;

    int chosen() const { return m_chosen; }

    void setChosen(int at);

    bool typing() const { return m_chosen == int(m_usual.size()); }

    QString minutes() const { return m_minutes; }

    void setMinutes(const QString& text);
    QString problem() const;
    QString hint() const;
    std::optional<int> value() const; // 0 = for good
    void set(int minutes);

signals:
    void changed();

private:
    std::vector<int> m_usual;
    Ends m_ends;
    int m_chosen = 0;
    QString m_minutes;
};

} // namespace updraft::fleet_ui
