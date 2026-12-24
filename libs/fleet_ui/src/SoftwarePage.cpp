#include "updraft/fleet_ui/SoftwarePage.h"
#include "updraft/ui_style/Layouts.h"
#include "updraft/ui_style/EmptyState.h"
#include "updraft/ui_style/Theme.h"

#include <QJsonObject>
#include <QLabel>
#include <QMap>
#include <QPushButton>
#include <QScrollArea>
#include "updraft/qt_convert/QtVersion.h"

namespace updraft::fleet_ui {

SoftwarePage::SoftwarePage(QWidget *parent) : QWidget(parent)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *inner = new QWidget;
    m_body = new QVBoxLayout(inner);
    m_body->setContentsMargins(0, 0, 4, 0);
    m_body->setSpacing(10);
    scroll->setWidget(inner);
    outer->addWidget(scroll);
}

QList<SoftwarePage::Product> SoftwarePage::summarize(const QJsonArray &machines)
{
    QMap<QString, QMap<QString, int>> counts;   // product -> version -> machines
    QMap<QString, int> vendor;
    for (const QJsonValue &m : machines)
        for (const QJsonValue &p : m.toObject().value(u"products").toArray()) {
            const QJsonObject o = p.toObject();
            counts[o.value(u"product").toString()][o.value(u"installed").toString()]++;
            if (o.value(u"delivery").toString() == u"vendor") vendor[o.value(u"product").toString()]++;
        }
    QList<Product> out;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        Product p;
        p.name = it.key();
        p.vendorMachines = vendor.value(it.key());
        std::optional<QtVersion> best;
        for (auto v = it->cbegin(); v != it->cend(); ++v) {
            p.versions.append({v.key(), v.value()});
            p.machines += v.value();
            if (const auto ver = QtVersion::parse(v.key()); ver && (!best || *ver > *best)) { best = ver; p.newest = v.key(); }
        }
        std::stable_sort(p.versions.begin(), p.versions.end(), [](const VersionBar::Segment &a, const VersionBar::Segment &b) {
            const auto va = QtVersion::parse(a.version), vb = QtVersion::parse(b.version);
            if (va && vb) return *va > *vb;
            return bool(va) > bool(vb);
        });
        for (const auto &s : p.versions) if (s.version != p.newest) p.behind += s.machines;
        out.append(p);
    }
    return out;
}

void SoftwarePage::setMachines(const QJsonArray &machines)
{
    ui_style::Layouts::clear(m_body);
    m_cards = 0;
    const auto products = summarize(machines);
    if (products.isEmpty()) {
        m_body->addWidget(new ui_style::EmptyState(ui_style::Glyph::Package, QStringLiteral("No software reported yet"),
                                         QStringLiteral("Agents have not reported any products.")));
        return;
    }
    for (const Product &p : products) {
        auto *f = new QFrame;
        f->setObjectName(QStringLiteral("card"));
        auto *l = new QVBoxLayout(f);
        l->setContentsMargins(14, 12, 14, 12);
        const QString vendor = p.vendorMachines == 0 ? QString() : p.vendorMachines == p.machines ? QStringLiteral(" · Vendor installer") : QStringLiteral(" · Vendor installer on %1").arg(p.vendorMachines);
        auto *title = new QLabel(QStringLiteral("<b>%1</b>").arg(p.name.toHtmlEscaped()));
        auto *sub = new QLabel(p.behind == 0 ? QStringLiteral("%1 machine%2, all on %3").arg(p.machines).arg(p.machines == 1 ? "" : "s").arg(p.newest.isEmpty() ? QStringLiteral("the same version") : p.newest)
                                             : QStringLiteral("%1 machines · %2 behind %3").arg(p.machines).arg(p.behind).arg(p.newest));
        sub->setText(sub->text() + vendor);
        sub->setProperty("muted", true);
        auto *bar = new VersionBar;
        bar->setSegments(p.versions);
        auto *push = new QPushButton(QStringLiteral("Push update…"));
        push->setAccessibleName(QStringLiteral("Push update for %1").arg(p.name));
        connect(push, &QPushButton::clicked, this, [this, n = p.name, v = p.behind > 0 ? p.newest : QString()] { emit pushRequested(n, v); });
        auto *head = new QHBoxLayout;
        auto *titles = new QVBoxLayout;
        titles->setSpacing(0);
        titles->addWidget(title);
        titles->addWidget(sub);
        head->addLayout(titles, 1);
        head->addWidget(push, 0, Qt::AlignTop);
        l->addLayout(head);
        l->addWidget(bar);
        m_body->addWidget(f);
        ++m_cards;
    }
    m_body->addStretch(1);
}

} // namespace updraft::fleet_ui
