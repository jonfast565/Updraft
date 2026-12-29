// +--------------------------------------------------------------------------------------------------+
// | File:        SetupSteps.h                                                                        |
// | Description: What is still to do until a fleet is of use, in the order it is done: from the root |
// |              certificate to the first package.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/quick_style/RowsModel.h"

#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// What is still to do until a fleet is of use, in the order it is done: from the root certificate to the first package.
// It only says so; who shows it opens the page for a step.
class UPDRAFT_FLEET_UI_EXPORT SetupSteps : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by the desk")
    // key, text, line (what has to come first, or ""), done, topic (the article about it)
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL)
    Q_PROPERTY(bool shown READ shown NOTIFY changed FINAL)
    Q_PROPERTY(bool hidden READ hidden NOTIFY changed FINAL) // there would be something to show
public:
    enum class State
    {
        Unknown, // or it does not apply: the step is left out
        Open,
        Done
    };

    struct Facts
    {
        bool mayAdd = false; // this person may add machines; without that none of it is theirs to do
        bool admin = false;
        bool root = false;
        bool key = false;
        int machines = 0;
        State factor = State::Unknown;
        State server = State::Unknown; // it approves what an admin asks for
        State package = State::Unknown;
    };

    explicit SetupSteps(QObject* parent = nullptr);
    void put(const Facts& facts);
    void hide(bool on);

    quick_style::RowsModel* rows() { return &m_rows; }

    bool shown() const { return !m_hides && m_rows.count() > 0; }

    bool hidden() const { return m_hides && m_rows.count() > 0; }

    QString first(const QString& key) const; // the step itself, or the one that has to come first

signals:
    void changed();

private:
    struct Step
    {
        QString key;
        QString text;
        QString topic;
        State state = State::Unknown;
        QString before; // the step that has to come first, "" without one
        QString line;   // and how that is said
    };

    static QList<Step> all(const Facts& facts);
    quick_style::RowsModel m_rows;
    QList<Step> m_steps;
    bool m_hides = false;
};

} // namespace updraft::fleet_ui
