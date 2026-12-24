#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/Sparkline.h"
#include "updraft/fleet_ui/StatTile.h"
#include "updraft/fleet_ui/VersionBar.h"

#include <QFrame>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QVBoxLayout>
#include <QWidget>

namespace updraft::fleet_ui {

// Four headline tiles, how each product's versions are spread, and the machines that need a person.
class UPDRAFT_FLEET_UI_EXPORT OverviewPage : public QWidget {
    Q_OBJECT
public:
    struct Attention { QString id, name, presence, reason; int severity = 0; };

    explicit OverviewPage(QWidget *parent = nullptr);
    void setHistory(const QJsonArray &days);   // GET /admin/compliance/history, all rules together
    void setData(const QJsonArray &machines, const QJsonObject &fleet, const QJsonArray &commands);

    void setWarnings(const QStringList &texts, bool urgent);   // certificates that end; none hides them

    // The pure parts, shared with the tests.
    static QList<Attention> attention(const QJsonArray &machines, const QDateTime &now, int limit = 5);
    static int compliantMachines(const QJsonArray &machines);   // no failing rule, nothing unknown and nothing excepted

    QList<StatTile *> tiles() const { return m_tiles; }
    QList<VersionBar *> versionBars() const { return m_bars; }
    Sparkline *history() const { return m_history; }
    int attentionRows() const { return m_attentionRows; }
    QLabel *warnings() const { return m_warnings; }

signals:
    void machineRequested(const QString &id);

private:
    void rebuildVersions(const QJsonObject &fleet);
    void rebuildAttention(const QJsonArray &machines);
    QLabel *m_warnings;
    QList<StatTile *> m_tiles;
    QList<VersionBar *> m_bars;
    QVBoxLayout *m_versions, *m_attention;
    int m_attentionRows = 0;
    QFrame *m_historyCard;   // hidden until two days are known
    Sparkline *m_history;
};

} // namespace updraft::fleet_ui
