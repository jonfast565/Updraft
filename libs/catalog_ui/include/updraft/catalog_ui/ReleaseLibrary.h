// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseLibrary.h                                                                    |
// | Description: The releases in the fleet server's library, and how it stands with those that the   |
// |              server fetches from GitHub.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/catalog_ui/CatalogStore.h"
#include "updraft/catalog_ui/Export.h"
#include "updraft/ui_style/Theme.h"

#include <QHash>

namespace updraft::fleet_ui
{

// The releases in the fleet server's library, and how it stands with those that the server fetches from GitHub. Empty
// while the console publishes anywhere else.
class UPDRAFT_CATALOG_UI_EXPORT ReleaseLibrary : public QObject
{
    Q_OBJECT
public:
    // One package whose releases come from GitHub, as the server tells it.
    struct Followed
    {
        QString repository;
        QString line; // where its newest release stands
        ui_style::Tone tone = ui_style::Tone::Neutral;
        QString looked; // "Looked at 14:05"
        bool busy = false;
    };

    ReleaseLibrary(ConsoleCore* core, CatalogStore* store, QObject* parent = nullptr);

    QStringList versions(const QString& product) const { return m_versions.value(product); } // the newest first

    std::optional<Followed> followed(const QString& package) const;
    QString whyNotCheck() const;
    void check(); // looks on GitHub now

signals:
    void changed();

private:
    static constexpr int kCalm = 20000;
    static constexpr int kBusy = 1500; // while it looks or fetches

    static Followed read(const QJsonObject& one);

    void load();
    void take(const QJsonObject& answer);

    ConsoleCore* m_core;
    CatalogStore* m_store;
    LiveTimer m_live;
    QHash<QString, QStringList> m_versions;
    QHash<QString, Followed> m_followed;
    bool m_loading = false;
    bool m_again = false;
};

} // namespace updraft::fleet_ui
