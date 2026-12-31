// +--------------------------------------------------------------------------------------------------+
// | File:        SavedRoot.h                                                                         |
// | Description: The main key while this computer keeps it: until when, or that there is no other    |
// |              copy.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/SureQuestion.h"
#include "updraft/people_ui/Export.h"

#include <QObject>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <string>

namespace updraft::fleet_ui
{

// The main key while this computer keeps it: until when, or that there is no other copy. Whoever gets into this
// computer has the whole fleet with it, so the overview says so for as long as it is here.
class UPDRAFT_PEOPLE_UI_EXPORT SavedRoot : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(QString text READ text NOTIFY changed FINAL) // "" when none is kept here
    Q_PROPERTY(int tone READ tone NOTIFY changed FINAL)
    Q_PROPERTY(bool copied READ copied NOTIFY changed FINAL) // it can be forgotten; otherwise it can only be copied
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
public:
    using Pick = std::function<QString()>; // the file a person chose, or ""
    explicit SavedRoot(QObject* parent = nullptr);

    void setPick(Pick pick) { m_pick = std::move(pick); }

    void setAsk(SureQuestion::Ask ask) { m_ask = std::move(ask); }

    void look(); // forgets the key when its time is up

    QString text() const { return m_text; }

    int tone() const;

    bool copied() const { return m_copied; }

    QString problem() const { return m_problem; }

    Q_INVOKABLE void saveCopy();
    Q_INVOKABLE void forget();

signals:
    void changed();

private:
    void show(const std::string& problem);
    Pick m_pick;
    SureQuestion::Ask m_ask;
    QString m_text;
    QString m_problem;
    bool m_copied = false;
};

} // namespace updraft::fleet_ui
