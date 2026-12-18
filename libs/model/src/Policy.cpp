#include "updraft/model/Policy.h"
#include "updraft/core/QtJson.h"
#include "updraft/core/QtTime.h"
#include "updraft/core/Rollout.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace updraft {

namespace {
std::optional<Version> ver(const QJsonValue &v) { return Version::parse(v.toString()); }

std::optional<Policy> failed(QString *error, const QString &msg)
{
    if (error)
        *error = QStringLiteral("policy: ") + msg;
    return std::nullopt;
}
} // namespace

std::optional<Policy> Policy::fromJson(const QByteArray &json, QString *error)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject())
        return failed(error, QStringLiteral("invalid JSON: ") + pe.errorString());
    const QJsonObject root = doc.object();

    Policy p;
    p.serial = root.value(u"serial").toInteger(-1);
    if (p.serial < 0)
        return failed(error, QStringLiteral("missing or invalid serial"));

    p.format = root.value(u"format").toInt(1);
    if (p.format < 1 || p.format > Policy::kSupportedFormat)
        return failed(error, QStringLiteral("format %1 needs a newer version of Updraft (this one reads up to %2)").arg(p.format).arg(Policy::kSupportedFormat));

    const QJsonObject products = root.value(u"products").toObject();
    for (auto it = products.begin(); it != products.end(); ++it) {
        const QJsonObject po = it.value().toObject();
        ProductPolicy pp;

        const QJsonObject channels = po.value(u"channels").toObject();
        for (auto c = channels.begin(); c != channels.end(); ++c) {
            const QJsonObject co = c.value().toObject();
            ChannelTarget t;
            const auto v = ver(co.value(u"version"));
            if (!v)
                return failed(error, QStringLiteral("%1/%2: invalid version").arg(it.key(), c.key()));
            t.version = *v;
            t.rolloutPct = co.value(u"rollout_pct").toInt(100);
            if (t.rolloutPct < 0 || t.rolloutPct > 100)
                return failed(error, QStringLiteral("%1/%2: rollout_pct out of range").arg(it.key(), c.key()));
            t.forceAfterHours = co.value(u"force_after_hours").toInt(-1);
            if (t.forceAfterHours < -1 || t.forceAfterHours > 24 * 365)
                return failed(error, QStringLiteral("%1/%2: force_after_hours out of range").arg(it.key(), c.key()));
            if (co.contains(u"install_at")) {
                t.installAt = QtTime::fromStd(InstallSchedule::parseTime(co.value(u"install_at").toString().toStdString()));
                if (!t.installAt)
                    return failed(error, QStringLiteral("%1/%2: install_at must be a date and time like 2026-12-20T02:00 or 2026-12-20T02:00:00Z").arg(it.key(), c.key()));
            }
            t.predownload = co.value(u"predownload").toBool(false);
            if (co.contains(u"next")) {
                t.next = ver(co.value(u"next"));
                if (!t.next)
                    return failed(error, QStringLiteral("%1/%2: invalid next").arg(it.key(), c.key()));
            }
            if (co.contains(u"previous")) {
                t.previous = ver(co.value(u"previous"));
                if (!t.previous)
                    return failed(error, QStringLiteral("%1/%2: invalid previous").arg(it.key(), c.key()));
            }
            pp.channels.insert(c.key(), t);
        }

        for (const QJsonValue &r : po.value(u"recalled").toArray()) {
            const auto v = ver(r);
            if (!v)
                return failed(error, QStringLiteral("%1: invalid recalled version").arg(it.key()));
            pp.recalled.insert(v->withoutBuild().toString());
        }

        const QJsonObject schedules = po.value(u"schedules").toObject();
        for (auto sc = schedules.begin(); sc != schedules.end(); ++sc) {
            if (!sc.key().startsWith(QStringLiteral("host-group:")))
                return failed(error, QStringLiteral("%1: schedule '%2' must be named host-group:<name>").arg(it.key(), sc.key()));
            std::string why;
            const auto s = InstallSchedule::fromJson(QtJson::fromQt(sc.value()), &why);
            if (!s)
                return failed(error, QStringLiteral("%1/%2: %3").arg(it.key(), sc.key(), QString::fromStdString(why)));
            pp.schedules.insert(sc.key(), *s);
        }

        const QJsonObject pins = po.value(u"pins").toObject();
        for (auto pin = pins.begin(); pin != pins.end(); ++pin) {
            const auto v = ver(pin.value());
            if (!v)
                return failed(error, QStringLiteral("%1: invalid pin '%2'").arg(it.key(), pin.key()));
            pp.pins.insert(pin.key(), *v);
        }

        const QJsonObject ovs = po.value(u"platform_overrides").toObject();
        for (auto plat = ovs.begin(); plat != ovs.end(); ++plat) {
            const QJsonObject chans = plat.value().toObject();
            for (auto c = chans.begin(); c != chans.end(); ++c) {
                const auto v = ver(c.value());
                if (!v)
                    return failed(error, QStringLiteral("%1: invalid override %2/%3").arg(it.key(), plat.key(), c.key()));
                pp.platformOverrides[plat.key()].insert(c.key(), *v);
            }
        }
        p.products.insert(it.key(), pp);
    }
    return p;
}

Resolution resolve(const Policy &policy, const ResolveContext &ctx)
{
    Resolution r;
    const auto pit = policy.products.constFind(ctx.product);
    if (pit == policy.products.cend()) {
        r.reason = QStringLiteral("product not in policy");
        return r;
    }
    const ProductPolicy &pp = *pit;

    std::optional<Version> target;
    std::optional<Version> fallback;

    // 1. Pins
    if (auto m = pp.pins.constFind(QStringLiteral("machine:") + ctx.machineId); m != pp.pins.cend()) {
        target = *m;
        r.reason = QStringLiteral("pinned (machine)");
    } else {
        for (const QString &g : ctx.hostGroups) {
            if (auto h = pp.pins.constFind(QStringLiteral("host-group:") + g); h != pp.pins.cend()) {
                target = *h;
                r.reason = QStringLiteral("pinned (host-group %1)").arg(g);
                break;
            }
        }
    }

    const auto cit = pp.channels.constFind(ctx.channel);
    if (cit != pp.channels.cend())
        fallback = cit->previous;

    // 2. Platform override, 3. channel with staged rollout
    if (!target) {
        const auto pov = pp.platformOverrides.constFind(ctx.platform);
        if (pov != pp.platformOverrides.cend() && pov->contains(ctx.channel)) {
            target = pov->value(ctx.channel);
            r.reason = QStringLiteral("platform override");
        } else if (cit != pp.channels.cend()) {
            // The rollout bucket only gates moving *up* to the channel version.
            // Recalls (channel lowered, or installed version recalled) apply to every machine.
            const Version &cv = cit->version;
            const int bucket = rolloutBucket(ctx.machineId, ctx.product, cv.toString());
            if (ctx.installed && *ctx.installed > cv) {
                target = cv;
                r.reason = QStringLiteral("channel %1 lowered below installed version").arg(ctx.channel);
            } else if (bucket < cit->rolloutPct) {
                target = cv;
                r.reason = QStringLiteral("channel %1").arg(ctx.channel);
            } else if (!ctx.installed) {
                target = cit->previous;
                r.reason = QStringLiteral("outside staged rollout; installing previous");
            } else if (pp.isRecalled(*ctx.installed)) {
                target = cit->previous ? cit->previous : std::optional<Version>(cv);
                r.reason = QStringLiteral("installed version recalled; leaving it regardless of rollout");
            } else if (cit->previous && *ctx.installed < *cit->previous) {
                target = cit->previous;
                r.reason = QStringLiteral("outside staged rollout; catching up to previous");
            } else {
                r.reason = QStringLiteral("outside staged rollout (bucket %1 >= %2%)").arg(bucket).arg(cit->rolloutPct);
                return r; // stay where we are
            }
        } else {
            r.reason = QStringLiteral("channel '%1' not defined").arg(ctx.channel);
            return r;
        }
    }

    // 4. Recall guard
    if (target && pp.isRecalled(*target)) {
        if (fallback && !pp.isRecalled(*fallback)) {
            target = fallback;
            r.reason += QStringLiteral("; target recalled, using previous");
        } else {
            r.action = Resolution::Action::Blocked;
            r.reason += QStringLiteral("; target recalled and no safe previous version");
            return r;
        }
    }

    if (!target) {
        r.reason = QStringLiteral("no target version");
        return r;
    }

    r.target = target;
    if (!ctx.installed)
        r.action = Resolution::Action::Install;
    else if (*target > *ctx.installed)
        r.action = Resolution::Action::Upgrade;
    else if (*target < *ctx.installed)
        r.action = Resolution::Action::Downgrade;
    else
        r.action = Resolution::Action::None;
    return r;
}

} // namespace updraft
