// +--------------------------------------------------------------------------------------------------+
// | File:        SectionChoice.h                                                                     |
// | Description: One component to tick.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/Export.h"

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace updraft::setup_ui
{

// One component to tick.
class UPDRAFT_SETUP_UI_EXPORT SectionChoice : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SectionsPage")
    Q_PROPERTY(QString key MEMBER key CONSTANT FINAL)
    Q_PROPERTY(QString name MEMBER name CONSTANT FINAL)
    Q_PROPERTY(QString note MEMBER note CONSTANT FINAL)
    Q_PROPERTY(bool fixed MEMBER fixed CONSTANT FINAL) // always installed
    Q_PROPERTY(bool on READ on WRITE set NOTIFY changed FINAL)
public:
    SectionChoice(const QString& key_, const QString& name_, const QString& note_, bool fixed_, bool on,
                  QObject* parent)
        : QObject(parent),
          key(key_),
          name(name_),
          note(note_),
          fixed(fixed_),
          m_on(on)
    {}

    bool on() const { return m_on; }

    void set(bool on);
    const QString key;
    const QString name;
    const QString note;
    const bool fixed;

signals:
    void changed();

private:
    bool m_on;
};

} // namespace updraft::setup_ui
