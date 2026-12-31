// +--------------------------------------------------------------------------------------------------+
// | File:        KeysDesk.h                                                                          |
// | Description: The page Keys: every key of the fleet in one list, what needs somebody first.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/people_ui/AccessKeysDesk.h"
#include "updraft/people_ui/ApproversDesk.h"
#include "updraft/people_ui/Export.h"
#include "updraft/people_ui/FleetDesk.h"
#include "updraft/people_ui/GitHubTokenForm.h"
#include "updraft/people_ui/JoiningDesk.h"
#include "updraft/people_ui/LostKeyGuide.h"
#include "updraft/people_ui/NewKeyForm.h"
#include "updraft/people_ui/SavedKeysDesk.h"
#include "updraft/people_ui/SavedRoot.h"

namespace updraft::fleet_ui
{

// The page Keys: every key of the fleet in one list, what needs somebody first. Whoever isn't an admin sees their own
// keys and the main one. What is done with a key is the work of the desk for its kind.
class UPDRAFT_PEOPLE_UI_EXPORT KeysDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* list READ list CONSTANT FINAL) // group, text, line, tone
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY chosenChanged FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(int pane READ pane NOTIFY changed FINAL)
    Q_PROPERTY(int needing READ needing NOTIFY changed FINAL)
    Q_PROPERTY(bool admin READ admin NOTIFY changed FINAL)
    Q_PROPERTY(QString machinesText READ machinesText NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::ApproversDesk* approvers READ approvers CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::SavedKeysDesk* mine READ mine CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::FleetDesk* fleet READ fleet CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::SavedRoot* savedRoot READ savedRoot CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::GitHubTokenForm* github READ github CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::AccessKeysDesk* programs READ programs CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::NewKeyForm* fresh READ fresh CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::LostKeyGuide* lost READ lost CONSTANT FINAL)
public:
    enum Pane
    {
        Main,
        Mine,
        Approving, // one who may approve, a request, or the rules
        Programs,
        GitHub,
        Machines,
        Lost
    };
    Q_ENUM(Pane)
    KeysDesk(ConsoleCore* core, SavedRoot* savedRoot, AccessKeysDesk* programs, JoiningDesk* joining,
             QObject* parent = nullptr);

    void setAsk(const SureQuestion::Ask& ask);
    void setShown(bool on); // the page is on screen
    void empty();           // signed out

    RowsModel* list() { return &m_list; }

    QString chosen() const { return m_chosen; }

    void choose(const QString& key);

    QString search() const { return m_search; }

    void setSearch(const QString& search);
    int pane() const;
    QString title() const;

    int needing() const { return m_needing; }

    bool admin() const;
    QString machinesText() const;

    ApproversDesk* approvers() { return &m_approvers; }

    SavedKeysDesk* mine() { return &m_mine; }

    FleetDesk* fleet() { return &m_fleet; }

    SavedRoot* savedRoot() { return m_savedRoot; }

    GitHubTokenForm* github() { return &m_github; }

    AccessKeysDesk* programs() { return m_programs; }

    NewKeyForm* fresh() { return &m_fresh; }

    LostKeyGuide* lost() { return &m_lost; }

    Q_INVOKABLE void showLost();

    Q_INVOKABLE void openMachines() { emit joiningWanted(); }

signals:
    void changed();
    void chosenChanged();
    void emptied(); // signed out: what is open closes
    void joiningWanted();
    void accountsWanted();

private:
    static QVariantMap row(const char* key, const QString& group, const QString& text, const QString& line,
                           ui_style::Tone tone = ui_style::Tone::Neutral);
    static bool approving(const QString& key); // a row of the ApproversDesk
    static bool waits(const QVariantMap& row); // somebody has to do something about it

    void load();
    void show();
    QVariantMap mainRow() const;
    QVariantMap mineRow() const;
    QList<QVariantMap> approverRows();
    QList<QVariantMap> programRows() const;
    bool isFound(const QVariantMap& row) const;
    void onMade(const QString& fingerprint);
    void follow(const QString& where);
    ConsoleCore* m_core;
    SavedRoot* m_savedRoot;
    AccessKeysDesk* m_programs;
    JoiningDesk* m_joining;
    ApproversDesk m_approvers;
    SavedKeysDesk m_mine;
    FleetDesk m_fleet;
    GitHubTokenForm m_github;
    NewKeyForm m_fresh;
    LostKeyGuide m_lost;
    RowsModel m_list;
    QString m_chosen = QStringLiteral("main");
    QString m_told; // the one chosenChanged was said for
    QString m_search;
    int m_needing = 0;
    bool m_shown = false;
};

} // namespace updraft::fleet_ui
