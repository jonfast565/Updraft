// +--------------------------------------------------------------------------------------------------+
// | File:        SessionsList.h                                                                      |
// | Description: Where an account is signed in, and ending one of these.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/people_ui/Export.h"

namespace updraft::fleet_ui
{

// Where an account is signed in, and ending one of these. Used for one's own and, by an admin, for others.
class UPDRAFT_PEOPLE_UI_EXPORT SessionsList : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by a desk")
    Q_PROPERTY(
        updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // text, line, whyNot (it can't be ended here)
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL) // it is not known, or one could not be ended
public:
    enum State
    {
        Shown,
        Loading,
        Empty,
        Failed
    };
    Q_ENUM(State)
    explicit SessionsList(QtFleetClient* client, QObject* parent = nullptr);
    void setPath(const QString& path); // "" = nobody's
    using Then = std::function<void(bool known)>;
    void load(Then then = {});

    RowsModel* rows() { return &m_rows; }

    int count() const { return m_rows.count(); }

    int state() const { return m_state; }

    QString problem() const { return m_problem; }

    Q_INVOKABLE void retry() { load(); }

    Q_INVOKABLE void end(const QString& id);

signals:
    void changed();

private:
    void show(const QJsonArray& sessions);
    QtFleetClient* m_client;
    RowsModel m_rows;
    QString m_path;
    QString m_problem;
    State m_state = Loading;
    QList<Then> m_waiting; // for the newest answer
    int m_turn = 0;        // whose answer is awaited
};

} // namespace updraft::fleet_ui
