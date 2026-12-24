#include "updraft/fleet_ui/SoftwareDesk.h"

namespace updraft::fleet_ui {

using ui_style::Tone;

SoftwareDesk::SoftwareDesk(ConsoleCore *core, QObject *parent)
    : QObject(parent), m_core(core), m_list({"text", "line", "tone"}), m_versions({"version", "machines", "share", "note"})
{
    connect(core->client(), &QtFleetClient::machinesChanged, this, &SoftwareDesk::refresh);
    connect(core->client(), &QtFleetClient::connectionChanged, this, &SoftwareDesk::changed);
    connect(core->session(), &SessionController::changed, this, &SoftwareDesk::changed);
}

void SoftwareDesk::refresh()
{
    m_got = true;
    m_products = SoftwarePage::summarize(m_core->client()->machines());
    show();
}

void SoftwareDesk::empty()
{
    m_got = false;
    m_products.clear();
    m_chosen.clear();
    show();
}

void SoftwareDesk::choose(const QString &product)
{
    if (product == m_chosen || m_list.rowOf(product) < 0) return;
    m_chosen = product;
    show();
}

SoftwarePage::Product SoftwareDesk::product() const
{
    for (const auto &p : m_products) if (p.name == m_chosen) return p;
    return {};
}

QString SoftwareDesk::lineOf(const SoftwarePage::Product &p)
{
    const QString machines = p.machines == 1 ? tr("1 machine") : tr("%1 machines").arg(p.machines);
    if (p.behind > 0) return tr("%1, %2 behind %3").arg(machines).arg(p.behind).arg(p.newest);
    return p.newest.isEmpty() ? tr("%1, all on the same version").arg(machines) : p.machines == 1 ? tr("%1, on %2").arg(machines, p.newest) : tr("%1, all on %2").arg(machines, p.newest);
}

void SoftwareDesk::show()
{
    QList<QVariantMap> rows, versions;
    for (const auto &p : m_products) rows << QVariantMap{{"key", p.name}, {"text", p.name}, {"line", lineOf(p)}, {"tone", int(p.behind > 0 ? Tone::Warning : Tone::Neutral)}};
    m_list.put(rows);
    if (m_list.rowOf(m_chosen) < 0) m_chosen = m_products.isEmpty() ? QString() : m_products.first().name;
    const auto p = product();
    for (const auto &v : p.versions) {
        const QString text = v.version.isEmpty() ? tr("Unknown") : v.version;
        versions << QVariantMap{{"key", text}, {"version", text}, {"machines", v.machines}, {"share", double(v.machines) / p.machines}, {"note", v.version == p.newest && !p.newest.isEmpty() ? tr("newest reported") : QString()}};
    }
    m_versions.put(versions);
    emit changed();
}

QString SoftwareDesk::vendor() const
{
    const auto p = product();
    if (p.vendorMachines == 0) return {};
    return p.vendorMachines == p.machines ? tr("Installed by the vendor's own installer.") : tr("Installed by the vendor's own installer on %1.").arg(p.vendorMachines);
}

int SoftwareDesk::state() const
{
    if (!m_products.isEmpty()) return Shown;
    if (!m_got) return m_core->client()->problem().isEmpty() ? Loading : Failed;
    return Empty;
}

QString SoftwareDesk::title() const
{
    static const QHash<int, QString> titles{{Loading, tr("Loading")}, {Empty, tr("No software reported yet")}, {Failed, tr("The software can't be loaded")}};
    return titles.value(state());
}

QString SoftwareDesk::words() const
{
    return state() == Empty ? tr("Agents have not reported any products.") : state() == Failed ? m_core->client()->problem() : QString();
}

QString SoftwareDesk::whyNot() const { return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator"); }

void SoftwareDesk::push()
{
    const auto p = product();
    if (!p.name.isEmpty()) m_core->openPush(fleet::CommandAction::Install, p.name, {}, nullptr, p.behind > 0 ? p.newest : QString());
}

} // namespace updraft::fleet_ui
