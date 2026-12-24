#include "updraft/fleet_ui/OverviewModel.h"
#include "updraft/fleet_ui/ChartItem.h"
#include "updraft/fleet_ui/CompliancePage.h"
#include "updraft/fleet_ui/OverviewPage.h"
#include "updraft/fleet_ui/ResultsDesk.h"
#include "updraft/qt_convert/QtVersion.h"
#include "updraft/ui_style/Theme.h"

#include <algorithm>

namespace updraft::fleet_ui {

using ui_style::Tone;

OverviewModel::OverviewModel(QObject *parent) : QObject(parent), m_attention({"name", "reason", "tone"}), m_versions({"name", "machines", "parts"}) {}

void OverviewModel::put(const QJsonArray &machines, const QJsonObject &fleet, const QJsonArray &commands)
{
    m_total = int(machines.size());
    m_online = int(std::count_if(machines.begin(), machines.end(), [](const QJsonValue &m) { return m.toObject().value(u"presence").toString() == u"Online"; }));
    m_compliant = OverviewPage::compliantMachines(machines);
    m_judged = std::any_of(machines.begin(), machines.end(), [](const QJsonValue &m) { return m.toObject().value(u"compliance").toObject().value(u"rate").toDouble(-1) >= 0; });
    m_waiting = int(std::count_if(commands.begin(), commands.end(), [&](const QJsonValue &c) { return !ResultsDesk::looksComplete(c.toObject(), ResultsDesk::targeted(c.toObject(), machines)); }));
    QList<QVariantMap> attention, versions;
    for (const auto &a : OverviewPage::attention(machines, QDateTime::currentDateTimeUtc(), m_total))
        attention << QVariantMap{{"key", a.id}, {"name", a.name}, {"reason", a.reason}, {"tone", int(a.severity == 4 || a.severity == 2 ? Tone::Danger : Tone::Warning)}};
    for (const QJsonValue &v : fleet.value(u"products").toArray()) {
        const QString name = v.toObject().value(u"product").toString();
        versions << QVariantMap{{"key", name}, {"name", name}, {"machines", v.toObject().value(u"machines").toInt()}, {"parts", parts(v.toObject().value(u"versions").toArray())}};
    }
    m_attention.put(attention);
    m_versions.put(versions);
    emit changed();
}

QVariantList OverviewModel::parts(const QJsonArray &versions)
{
    struct Part { QString version; int machines; };
    QList<Part> all;
    int sum = 0;
    for (const QJsonValue &v : versions) {
        const Part p{v.toObject().value(u"version").toString(), v.toObject().value(u"machines").toInt()};
        if (p.machines > 0) all << p;
        sum += p.machines;
    }
    std::stable_sort(all.begin(), all.end(), [](const Part &a, const Part &b) {
        const auto va = QtVersion::parse(a.version), vb = QtVersion::parse(b.version);
        return va && vb ? *va > *vb : va.has_value() > vb.has_value();   // what is no version comes last
    });
    QVariantList out;
    for (const Part &p : all) out << QVariantMap{{"version", p.version}, {"machines", p.machines}, {"share", double(p.machines) / std::max(1, sum)}};
    return out;
}

void OverviewModel::putWarnings(const QStringList &texts, bool urgent)
{
    m_warnings = texts.join(u'\n');
    m_urgent = urgent;
    emit changed();
}

int OverviewModel::warningTone() const { return int(m_urgent ? Tone::Danger : Tone::Warning); }

void OverviewModel::putDays(const QJsonArray &days)
{
    m_days = ChartItem::pointsOf(CompliancePage::historySamples(days));
    emit changed();
}

} // namespace updraft::fleet_ui
