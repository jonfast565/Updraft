// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptsAhead.h                                                                      |
// | Description: The scripts the fleet left here to run by themselves: which, and when next.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/RowsModel.h"
#include "updraft/ui/QtAgentClient.h"

#include <QtQml/qqmlregistration.h>

namespace updraft::ui
{

// The scripts the fleet left here to run by themselves: which, and when next. What they do is not shown, and nothing is
// changed here.
class UPDRAFT_UI_EXPORT ScriptsAhead : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AgentDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // name, next
    Q_PROPERTY(bool shown READ shown WRITE setShown NOTIFY shownChanged FINAL) // somebody looks at them
public:
    explicit ScriptsAhead(QtAgentClient* agent, QObject* parent = nullptr);

    quick_style::RowsModel* rows() { return &m_rows; }

    bool shown() const { return m_shown; }

    void setShown(bool on);

signals:
    void shownChanged();

private:
    void refresh();
    QtAgentClient* m_agent;
    quick_style::RowsModel m_rows;
    bool m_shown = false;
};

} // namespace updraft::ui
