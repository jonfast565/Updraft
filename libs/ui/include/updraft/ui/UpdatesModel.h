// +--------------------------------------------------------------------------------------------------+
// | File:        UpdatesModel.h                                                                      |
// | Description: The list of the Updates page: every product, and the fleet's scripts and downloads  |
// |              while they run, in groups.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"
#include "updraft/ui/ProductView.h"
#include "updraft/ui/QtAgentClient.h"

#include <QAbstractListModel>
#include <QtQml/qqmlregistration.h>

namespace updraft::ui
{

// The list of the Updates page: every product, and the fleet's scripts and downloads while they run, in groups. One of
// them is selected, by its key, and stays so through a refresh.
class UPDRAFT_UI_EXPORT UpdatesModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AgentDesk")
    Q_PROPERTY(int count READ rowCount NOTIFY rowsChanged FINAL)
    Q_PROPERTY(bool anything READ anything NOTIFY rowsChanged FINAL) // there is something, whatever the search shows
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY rowsChanged FINAL)
    Q_PROPERTY(int ready READ ready NOTIFY rowsChanged FINAL) // updates that can be installed, shown or not
    Q_PROPERTY(QString current READ current WRITE select NOTIFY currentChanged FINAL)
public:
    enum Role
    {
        KeyRole = Qt::UserRole + 1,
        NameRole,
        GroupRole,
        LineRole,
        ToneRole,
        VersionRole,
        HueRole,
        GlyphRole,
        ProgressRole
    };
    enum class Group
    {
        Ready,
        Working,
        Other,
        Current
    };

    struct Row
    {
        QString key;
        QString name;
        QString line;
        QString version;
        Group group = Group::Other;
        ui_style::Tone tone = ui_style::Tone::Neutral;
        double progress = -1; // 0..1 while it is being installed
        bool product = true;
        bool asks = false; // it waits for the person: first in its group
        bool operator==(const Row&) const = default;
    };

    explicit UpdatesModel(QtAgentClient* agent, QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool anything() const { return !m_all.isEmpty(); }

    QString search() const { return m_search; }

    void setSearch(const QString& text);
    int ready() const;

    QString current() const { return m_current; }

    void select(const QString& key);                  // one that the search hides ends the search
    ProductView product() const;                      // the selected one, or an empty one
    QJsonObject work() const;                         // what is being done with the selection, or {}
    QJsonObject workOn(const QString& product) const; // the install of this product that runs, holds or waits, or {}

    static QString productKey(const QString& name) { return QStringLiteral("product:") + name; }

signals:
    void rowsChanged();
    void currentChanged();
    void refreshed(); // after every change of the agent's facts

private:
    void refresh();
    QList<Row> rows() const;
    Row row(const ProductView& p) const;
    static Row row(const QJsonObject& work);
    static Group group(const ProductView& p);
    static QString groupName(Group g);
    QList<Row> found() const;
    static bool holds(const QList<Row>& rows, const QString& key);
    void show();
    void put(QList<Row> rows);
    QtAgentClient* m_agent;
    // m_rows: what the search shows
    QList<Row> m_all;
    QList<Row> m_rows;
    QString m_current;
    QString m_search;
};

} // namespace updraft::ui
