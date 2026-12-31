// +--------------------------------------------------------------------------------------------------+
// | File:        MachineSettingsDesk.h                                                               |
// | Description: "Settings" on the Machines page without its window: for whom the fleet sets         |
// |              something (everyone, a category, a group, one machine), what holds there and where  |
// |              it comes from, and what waits for a person's signature.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/FleetSettings.h"
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/settings_ui/SettingForm.h"

#include <QObject>

#include <memory>
#include <vector>

namespace updraft::fleet_ui
{

class ConsoleCore;
class PlaceOffers;
class SettingPlaces;
class SettingsApproval;
class SettingStands;

using settings_ui::SettingForm;

// "Settings" on the Machines page without its window: for whom the fleet sets something (everyone, a category, a group,
// one machine), what holds there and where it comes from, and what waits for a person's signature.
class UPDRAFT_FLEET_UI_EXPORT MachineSettingsDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* places READ places CONSTANT FINAL) // group, text, line
    Q_PROPERTY(updraft::quick_style::RowsModel* settings READ settings CONSTANT
                   FINAL) // group, text, value, from, note, own, byPerson
    Q_PROPERTY(updraft::settings_ui::SettingForm* form READ form CONSTANT FINAL)
    // text, line, tone, machine: how the chosen setting of the operating system stands; `machine`: one of those where
    // it isn't in place
    Q_PROPERTY(updraft::quick_style::RowsModel* stands READ stands CONSTANT FINAL)
    Q_PROPERTY(QString place READ place WRITE setPlace NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL)
    Q_PROPERTY(QString reach READ reach NOTIFY changed FINAL)       // "3 machines"
    Q_PROPERTY(QString standing READ standing NOTIFY changed FINAL) // what a machine made of its settings
    Q_PROPERTY(int standingTone READ standingTone NOTIFY changed FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(bool onlySet READ onlySet WRITE setOnlySet NOTIFY changed FINAL)
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY changed FINAL) // the setting
    Q_PROPERTY(QString whyNotChange READ whyNotChange NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotClear READ whyNotClear NOTIFY changed FINAL)
    Q_PROPERTY(bool ordered READ ordered NOTIFY changed FINAL) // a group: its place counts
    Q_PROPERTY(bool canUp READ canUp NOTIFY changed FINAL)
    Q_PROPERTY(bool canDown READ canDown NOTIFY changed FINAL)
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL) // in place of all of it
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)
    // for whom else
    Q_PROPERTY(int offerKind READ offerKind WRITE setOfferKind NOTIFY offered FINAL)
    Q_PROPERTY(QString offerSearch READ offerSearch WRITE setOfferSearch NOTIFY offered FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* offers READ offers CONSTANT FINAL) // text, line
    Q_PROPERTY(QString noOffer READ noOffer NOTIFY offered FINAL)
    // a person's signature
    Q_PROPERTY(int waiting READ waiting NOTIFY changed FINAL) // machines
    Q_PROPERTY(QString approveText READ approveText NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* approving READ approving CONSTANT
                   FINAL) // text, value, line: what would be approved
    Q_PROPERTY(QString approveRest READ approveRest NOTIFY approveWanted FINAL)   // what goes, because it is not listed
    Q_PROPERTY(QString approveDoubt READ approveDoubt NOTIFY approveWanted FINAL) // names in it that nobody vouched for
public:
    using Place = FleetSettings::Place;

    enum State
    {
        Shown,
        Loading,
        Failed,
        NotAllowed
    };
    Q_ENUM(State)

    enum OfferKind
    {
        Categories,
        Groups,
        Machines
    };
    Q_ENUM(OfferKind)
    explicit MachineSettingsDesk(ConsoleCore* core, QObject* parent = nullptr);
    ~MachineSettingsDesk() override;

    void setAsk(SureQuestion::Ask ask) { m_ask = std::move(ask); }

    void setShown(bool shown);
    void empty();

    FleetSettings* source() { return &m_source; }

    RowsModel* places() { return &m_places; }

    RowsModel* settings() { return &m_rows; }

    SettingForm* form() { return &m_form; }

    RowsModel* stands();

    QString place() const;

    void setPlace(const QString& key);

    void propose(const QString& machine, const QString& path,
                 const base::Json& value); // saved for it, then asks for the signature
    void open(const Place& place);         // also one that nothing is set for yet

    QString name() const;

    QString reach() const;
    QString standing() const;
    int standingTone() const;

    QString search() const { return m_search; }

    void setSearch(const QString& search);

    bool onlySet() const { return m_onlySet; }

    void setOnlySet(bool on);

    QString chosen() const { return m_chosen; }

    void choose(const QString& path);
    QString whyNotChange() const;
    QString whyNotClear() const;

    bool ordered() const { return groupAt() >= 0; }

    bool canUp() const { return groupAt() > 0 && whyNotSet().isEmpty(); }

    bool canDown() const { return ordered() && groupAt() + 1 < m_source.groups().size() && whyNotSet().isEmpty(); }

    int state() const;
    QString title() const;
    QString words() const;

    QString note() const { return state() == Shown ? m_source.problem() : QString(); }

    int offerKind() const;

    void setOfferKind(int kind);

    QString offerSearch() const;

    void setOfferSearch(const QString& search);

    RowsModel* offers();

    QString noOffer() const;

    int waiting() const { return m_source.waitingCount(); }

    QString approveText() const
    {
        return waiting() == 1 ? tr("Approve for 1 machine…") : tr("Approve for %1 machines…").arg(waiting());
    }

    RowsModel* approving();

    QString approveDoubt() const;
    QString approveRest() const;

    // What a person reads before approving: every part of every value, and nothing in it that could look like something
    // else.
    static QList<QVariantMap> describe(const FleetSettings::Waiting& all, const keys::MachineDesk::Names& names = {});
    static QString valueText(const SettingsSchema::Entry& e, const base::Json& v); // in one line

    Q_INVOKABLE void change();
    Q_INVOKABLE void clear();
    Q_INVOKABLE void move(int by);
    Q_INVOKABLE void offer(); // starts choosing for whom else
    Q_INVOKABLE void askToApprove();
    Q_INVOKABLE void approve(); // exactly what was shown
    Q_INVOKABLE void dropApproving();

    Q_INVOKABLE void retry() { m_source.load(); }

signals:
    void changed();
    void offered();
    void offerWanted();
    void approveWanted();
    void approveDone();

private:
    void offerKnown(const QJsonArray& machines);
    static QStringList channelsOf(const QJsonArray& machines);
    QString whyNotSet() const; // it steers machines: an admin

    QString roleWhy() const;

    int groupAt() const { return m_place.scope == u"group" ? int(m_source.groups().indexOf(m_place.name)) : -1; }

    const SettingsSchema::Entry* entry() const { return SettingsSchema::find(m_chosen.toStdString()); }

    QString fromText(const QString& from) const;
    QVariantMap rowOf(const SettingsSchema::Entry& e, const base::Json& here, const base::Json& everyone) const;
    void askServer();
    void loaded();
    void showPlaces();
    void showSettings();
    void showOffers();
    std::vector<Place> placesOf(const QString& scope) const;
    QVariantMap placeRow(const Place& place, const QString& title) const;
    ConsoleCore* m_core;
    FleetSettings m_source;
    std::unique_ptr<SettingPlaces> m_among;
    std::unique_ptr<PlaceOffers> m_offers;
    std::unique_ptr<SettingStands> m_stands;
    std::unique_ptr<SettingsApproval> m_approval;
    SettingForm m_form;
    RowsModel m_places;
    RowsModel m_rows;
    LiveTimer m_live;
    SureQuestion::Ask m_ask;
    Place m_place;
    QString m_search;
    QString m_chosen;
    bool m_onlySet = false;
};

} // namespace updraft::fleet_ui
