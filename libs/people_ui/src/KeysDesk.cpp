#include "updraft/people_ui/KeysDesk.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/PrivateScripts.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"

#include <algorithm>

namespace updraft::fleet_ui
{

using keys::KeyRing;
using keys::KnownFleet;
using ui_style::Tone;

KeysDesk::KeysDesk(ConsoleCore* core, SavedRoot* savedRoot, AccessKeysDesk* programs, JoiningDesk* joining,
                   QObject* parent)
    : QObject(parent),
      m_core(core),
      m_savedRoot(savedRoot),
      m_programs(programs),
      m_joining(joining),
      m_approvers(core),
      m_fleet(core->fleetTrust(), core->client()),
      m_github(core),
      m_fresh(core, &m_approvers, programs),
      m_lost(core, &m_approvers),
      m_list({ "group", "text", "line", "tone" })
{
    connect(core->fleetTrust(), &FleetTrust::changed, &m_mine, &SavedKeysDesk::refresh); // whose they are
    connect(core->fleetTrust(), &FleetTrust::keySwitched, &m_mine, &SavedKeysDesk::refresh);
    connect(&m_mine, &SavedKeysDesk::saved, core->privateScripts(), &PrivateScripts::savedKeysChanged);
    connect(&m_fresh, &NewKeyForm::ringChanged, &m_mine, &SavedKeysDesk::refresh);
    connect(&m_fresh, &NewKeyForm::ringChanged, core->privateScripts(), &PrivateScripts::savedKeysChanged);
    connect(&m_fresh, &NewKeyForm::made, this, &KeysDesk::onMade);
    connect(&m_lost, &LostKeyGuide::wanted, this, &KeysDesk::follow);

    const auto onRequestWanted = [this](const QString& fingerprint)
    {
        choose(QStringLiteral("ask:") + fingerprint);
    };

    connect(&m_fresh, &NewKeyForm::requestWanted, this, onRequestWanted);
    connect(&m_approvers, &ApproversDesk::changed, this, &KeysDesk::show);
    connect(&m_mine, &SavedKeysDesk::changed, this, &KeysDesk::show);
    connect(&m_fleet, &FleetDesk::changed, this, &KeysDesk::show);
    connect(&m_github, &GitHubTokenForm::changed, this, &KeysDesk::show);
    connect(savedRoot, &SavedRoot::changed, this, &KeysDesk::show);
    connect(programs, &AccessKeysDesk::changed, this, &KeysDesk::show);
    connect(joining, &JoiningDesk::changed, this, &KeysDesk::show);
    connect(core->session(), &SessionController::changed, this, &KeysDesk::show);
    connect(core->session(), &SessionController::forgotten, &m_github, &GitHubTokenForm::empty);

    const auto onConnectionChanged = [this](bool on)
    {
        if (on && m_shown)
        {
            load();
        }
    };

    connect(core->client(), &QtFleetClient::connectionChanged, this, onConnectionChanged);
    show();
}

void KeysDesk::setAsk(const SureQuestion::Ask& ask)
{
    m_fleet.setAsk(ask);
    m_mine.setAsk(ask);
    m_github.setAsk(ask);
}

bool KeysDesk::admin() const
{
    const SessionController* session = m_core->session();

    return session->person() && !session->ended() && session->session()->may("admin");
}

void KeysDesk::setShown(bool on)
{
    m_shown = on;

    if (on)
    {
        m_mine.refresh();
        load();
    }
}

void KeysDesk::load()
{
    m_github.load();

    if (m_core->session()->person() && !m_core->session()->ended())
    {
        m_programs->load();
    }

    if (admin())
    {
        m_approvers.load();
    }
}

void KeysDesk::empty()
{
    m_search.clear();
    m_approvers.empty();
    m_lost.begin();
    m_fresh.close();
    choose(QStringLiteral("main"));
    emit emptied();
}

bool KeysDesk::approving(const QString& key)
{
    return key == u"fleet" || key == u"trust" || key == u"who" || key.startsWith(u"ask:") || key.startsWith(u"id:");
}

int KeysDesk::pane() const
{
    static const QHash<QString, Pane> panes
    {
        {
            QStringLiteral("main"),
            Main
        },
        {
            QStringLiteral("mine"),
            Mine
        },
        {
            QStringLiteral("programs"),
            Programs
        },
        {
            QStringLiteral("github"),
            GitHub
        },
        {
            QStringLiteral("machines"),
            Machines
        },
        {
            QStringLiteral("lost"),
            Lost
        }
    };

    return panes.value(m_chosen, Approving);
}

void KeysDesk::choose(const QString& key)
{
    m_chosen = key;

    if (approving(key))
    {
        return m_approvers.setChosen(key); // it says what is there now, and show() follows
    }

    show();
}

void KeysDesk::setSearch(const QString& search)
{
    m_search = search;
    show();
}

// It is where it was: a person comes back to it between its steps.
void KeysDesk::showLost()
{
    choose(QStringLiteral("lost"));
}

QVariantMap KeysDesk::row(const char* key, const QString& group, const QString& text, const QString& line, Tone tone)
{
    return { { "key", key }, { "group", group }, { "text", text }, { "line", line }, { "tone", int(tone) } };
}

QVariantMap KeysDesk::mainRow() const
{
    const bool only = !m_savedRoot->text().isEmpty() && !m_savedRoot->copied();
    const bool wrong = !m_fleet.trouble().isEmpty() || !m_savedRoot->problem().isEmpty();
    const QString line = wrong              ? tr("Something is wrong")
                         : only             ? tr("There is no copy of it")
                         : !m_fleet.known() ? tr("No root certificate")
                                            : m_fleet.fleet();

    return row("main", tr("Fleet"), tr("Main key"), line,
               wrong || only     ? Tone::Danger
               : m_fleet.known() ? Tone::Neutral
                                 : Tone::Warning);
}

// Nobody has to have one, but one that approves nothing, or soon won't, is worth a look.
QVariantMap KeysDesk::mineRow() const
{
    const auto active = KeyRing::shared().approver();
    const auto me = active ? KnownFleet::shared().holder(active->publicKey) : std::nullopt;
    const bool ends = me && me->until() - base::Time::now() <= me->renewBefore();
    const QString line = ends ? tr("Until %1").arg(ApproverChange::day(me->until())) : m_mine.inUse();

    return row("mine", tr("Yours"), tr("Your approval keys"), line,
               !m_mine.trouble().isEmpty() ? Tone::Danger
               : active && (!me || ends)   ? Tone::Warning
                                           : Tone::Neutral);
}

// Until they are known, one row says why.
QList<QVariantMap> KeysDesk::approverRows()
{
    if (!admin())
    {
        return {};
    }

    if (m_approvers.state() == ApproversDesk::Loading)
    {
        return { row("who", tr("People"), tr("Who may approve"), tr("Loading")) };
    }

    if (m_approvers.state() == ApproversDesk::Failed)
    {
        return { row("who", tr("People"), tr("Who may approve"), tr("Can't be loaded"), Tone::Danger) };
    }

    return m_approvers.list()->rows();
}

QList<QVariantMap> KeysDesk::programRows() const
{
    QList<QVariantMap> rows;

    if (m_core->session()->person() && !m_core->session()->ended())
    {
        const int n = m_programs->rows()->count();
        const QString line = m_programs->state() == AccessKeysDesk::Loading  ? tr("Loading")
                             : m_programs->state() == AccessKeysDesk::Failed ? tr("Can't be loaded")
                             : n == 0                                        ? tr("None")
                             : n == 1                                        ? tr("1 key")
                                                                             : tr("%1 keys").arg(n);

        rows << row("programs", tr("Programs"), tr("Access keys"), line,
                    m_programs->state() == AccessKeysDesk::Failed ? Tone::Danger : Tone::Neutral);
    }

    if (admin() && !m_github.line().isEmpty())
    {
        rows << row("github", tr("Programs"), tr("GitHub token"), m_github.line());
    }

    if (m_core->client()->configured() && !m_core->session()->ended() && m_joining->state() != JoiningDesk::NotAllowed)
    {
        rows << row("machines", tr("Machines"), tr("Keys of machines"), machinesText(),
                    m_joining->waiting() > 0 ? Tone::Warning : Tone::Neutral);
    }

    return rows;
}

QString KeysDesk::machinesText() const
{
    const int n = m_joining->waiting();

    if (m_joining->state() == JoiningDesk::Loading)
    {
        return tr("Loading");
    }

    if (m_joining->state() == JoiningDesk::Failed)
    {
        return tr("Can't be loaded");
    }

    return n == 0 ? tr("Nothing to check") : n == 1 ? tr("1 to check") : tr("%1 to check").arg(n);
}

bool KeysDesk::isFound(const QVariantMap& row) const
{
    const QString wanted = m_search.trimmed();

    return row.value(QStringLiteral("text")).toString().contains(wanted, Qt::CaseInsensitive) ||
           row.value(QStringLiteral("line")).toString().contains(wanted, Qt::CaseInsensitive);
}

// Machines that are behind catch up by themselves.
bool KeysDesk::waits(const QVariantMap& row)
{
    const QString key = row.value(QStringLiteral("key")).toString();
    const int tone = row.value(QStringLiteral("tone")).toInt();

    return key.startsWith(u"ask:") || (key != u"trust" && (tone == int(Tone::Warning) || tone == int(Tone::Danger)));
}

void KeysDesk::show()
{
    QList<QVariantMap> all{ mainRow() };

    all << approverRows() << programRows();

    const auto isFleets = [](const QVariantMap& row)
    {
        return row.value(QStringLiteral("group")).toString() == tr("Fleet");
    };

    all.insert(std::ranges::find_if_not(all, isFleets), mineRow());

    QList<QVariantMap> first;
    QList<QVariantMap> rest;

    for (QVariantMap& one : all)
    {
        const bool needs = waits(one);

        if (needs)
        {
            one[QStringLiteral("group")] = tr("Needs you");
        }

        (needs ? first : rest) << one;
    }

    m_needing = int(first.size());

    const auto isHidden = [this](const QVariantMap& row)
    {
        return !isFound(row);
    };

    QList<QVariantMap> rows = first + rest;

    rows.removeIf(isHidden);
    m_list.put(rows);

    if (approving(m_chosen))
    {
        const bool shown = m_approvers.state() == ApproversDesk::Shown;

        m_chosen = !admin() ? QStringLiteral("main") : shown ? m_approvers.chosen() : m_chosen;
    }

    if (m_told != m_chosen)
    {
        m_told = m_chosen;
        emit chosenChanged();
    }

    emit changed();
}

QString KeysDesk::title() const
{
    static const QHash<int, QString> titles
    {
        {
            Main,
            tr("Main key")
        },
        {
            Mine,
            tr("Your approval keys")
        },
        {
            Programs,
            tr("Access keys")
        },
        {
            GitHub,
            tr("GitHub token")
        },
        {
            Machines,
            tr("Keys of machines")
        },
        {
            Lost,
            tr("Lost or stolen")
        }
    };

    return titles.value(pane());
}

// An admin may have the main key at hand; anybody else reads the fingerprint out to one who has.
void KeysDesk::onMade(const QString& fingerprint)
{
    m_core->showNotice(tr("Your key is made. It waits to be granted."), Tone::Success);

    if (!admin())
    {
        return choose(QStringLiteral("mine"));
    }

    auto then = [this, fingerprint](bool ok)
    {
        choose(ok ? QStringLiteral("ask:") + fingerprint : QStringLiteral("mine"));
    };

    m_approvers.work()->load(std::move(then));
}

void KeysDesk::follow(const QString& where)
{
    if (where == u"accounts")
    {
        emit accountsWanted();
    }
    else if (where == u"joining")
    {
        emit joiningWanted();
    }
    else if (where == u"new")
    {
        m_fresh.begin();
    }
    else
    {
        choose(where);
    }
}

} // namespace updraft::fleet_ui
