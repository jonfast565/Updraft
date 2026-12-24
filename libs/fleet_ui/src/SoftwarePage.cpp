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

void SoftwarePage::setMachines(const QJsonArray &machines)
{
    ui_style::Layouts::clear(m_body);
    m_cards = 0;
    const auto products = ProductList::of(machines);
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
