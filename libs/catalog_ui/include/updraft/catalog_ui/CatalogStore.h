// +--------------------------------------------------------------------------------------------------+
// | File:        CatalogStore.h                                                                      |
// | Description: The software catalogue where the fleet publishes it: read, and changed.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/catalog_ui/Export.h"
#include "updraft/console_core/ApprovalQuestion.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/Publishing.h"
#include "updraft/fleet_forms/LiveTimer.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/keys/State.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Grant.h"
#include "updraft/model/Policy.h"
#include "updraft/pictures/IconFiles.h"
#include "updraft/publish/CatalogChanges.h"
#include "updraft/quick_style/PictureShelf.h"

#include <QPointer>

namespace updraft::fleet_ui
{

// The software catalogue where the fleet publishes it: read, and changed. A fleet server that approves is asked for a
// change; anywhere else a person's key approves the whole of it. A grant, which lets a package onto machines, always
// needs a person's key.
class UPDRAFT_CATALOG_UI_EXPORT CatalogStore : public QObject
{
    Q_OBJECT
public:
    enum State
    {
        Loading,
        Nowhere,
        Failed,
        Ready
    }; // Nowhere: nobody said where things are published

    using Done = std::function<void(const QString& why)>; // "" once it is published; never when they called it off

    struct Edit
    {
        publish::CatalogChanges changes;
        std::optional<Grant> grant; // comes first; its number and time are filled in
        std::string pictured;       // the package that `icon` is for
        std::optional<pictures::IconFiles> icon;
        ApprovalQuestion question; // put only when a key is needed
    };

    explicit CatalogStore(ConsoleCore* core, QObject* parent = nullptr);
    void setPublishing(Publishing* publishing); // has to outlive this
    void load();
    void forget();

    State state() const;

    const QString& problem() const { return m_problem; } // why it failed

    const Catalog& catalog() const { return m_editor.catalog(); }

    bool known() const { return state() == Ready; }

    QString doubt() const;                               // why machines would not take the one that is there
    QString versionOf(const std::string& package) const; // that the policy names, "" = none
    QString
    approvedVersionOf(const std::string& package) const; // the same, "" when machines would not take that policy

    bool byServer() const { return m_publishing && m_publishing->byServer(); }

    publish::Destination::Kind kind() const
    {
        return m_publishing ? m_publishing->destination().kind : publish::Destination::Kind::None;
    }

    bool busy() const { return m_busy; }

    QString whyNot() const; // this person can't change it now

    bool asksForKey(const Edit& e) const { return e.grant || !byServer(); }

    void submit(Edit edit, Done done);
    void approveAgain(Done done); // looked through, and good again

    quick_style::PictureShelf* pictures() const { return m_pictures; }

signals:
    void changed();

private:
    using File = publish::PolicyFile;

    static QString q(const std::string& s);

    std::string place() const; // that what was read came from
    std::string token(const std::string& saved) const;
    void took(const base::Result<File>& catalog, const base::Result<File>& policy);
    void begin(Edit edit, const keys::KeyRef& ref, Done done);
    std::string approve(Grant g, const std::string& key, base::Json* change) const;
    void make(publish::CatalogChanges changes, const std::string& key, Done done);
    void askServer(const publish::CatalogChanges& changes, Done done);
    void publish(publish::CatalogEditor editor, const std::string& key, Done done);
    void finish(const QString& why, const Done& done);
    void fetch(const QString& hash);

    ConsoleCore* m_core;
    QPointer<Publishing> m_publishing;
    LiveTimer m_live;
    quick_style::PictureShelf* m_pictures;
    publish::CatalogEditor m_editor;
    File m_file;
    std::optional<Policy> m_policy;
    File m_policyFile;
    std::string m_from;
    QString m_problem;
    bool m_got = false;
    bool m_loading = false;
    bool m_again = false;
    bool m_busy = false;
};

} // namespace updraft::fleet_ui
