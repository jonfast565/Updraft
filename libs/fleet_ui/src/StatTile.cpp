#include "updraft/fleet_ui/StatTile.h"

#include <QVBoxLayout>

namespace updraft::fleet_ui {

StatTile::StatTile(const QString &title, QWidget *parent)
    : QFrame(parent), m_title(new QLabel(title)), m_value(new QLabel(QStringLiteral("–"))), m_detail(new QLabel)
{
    setObjectName(QStringLiteral("card"));
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(14, 12, 14, 12);
    l->setSpacing(2);
    m_title->setProperty("muted", true);
    QFont f = m_value->font();
    f.setPointSizeF(f.pointSizeF() * 1.8);
    f.setWeight(QFont::DemiBold);
    f.setFeature("tnum", 1);
    m_value->setFont(f);
    m_detail->setProperty("muted", true);
    for (QLabel *x : {m_title, m_value, m_detail}) l->addWidget(x);
    setAccessibleName(title);
}

void StatTile::setValue(const QString &value, const QString &detail)
{
    m_value->setText(value);
    m_detail->setText(detail);
    m_detail->setVisible(!detail.isEmpty());
    setAccessibleDescription(QStringLiteral("%1 %2").arg(value, detail));
}

} // namespace updraft::fleet_ui
