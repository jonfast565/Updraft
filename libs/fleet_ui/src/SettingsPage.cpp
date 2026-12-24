#include "updraft/fleet_ui/SettingsPage.h"
#include "updraft/ui_style/Theme.h"

#include <QFormLayout>
#include <QScrollArea>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

SettingsPage::SettingsPage(QWidget *parent)
    : QWidget(parent), m_signIn(new QPushButton(QStringLiteral("Sign in…"))), m_server(new QLabel), m_result(new QLabel)
{
    m_server->setTextFormat(Qt::PlainText);
    m_server->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_server->setAccessibleName(QStringLiteral("Fleet server"));
    m_signIn->setObjectName(QStringLiteral("primary"));
    m_result->setWordWrap(true);
    m_result->setObjectName(QStringLiteral("callout"));
    m_result->setMargin(8);
    auto *card = new QFrame;
    card->setObjectName(QStringLiteral("card"));
    auto *form = new QFormLayout(card);
    form->setContentsMargins(16, 14, 16, 14);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);   // a Mac would centre the row
    form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
    auto *line = new QHBoxLayout;
    line->addWidget(m_server, 1);
    line->addWidget(m_signIn);
    form->addRow(QStringLiteral("Fleet server"), line);
    form->addRow(m_result);
    m_result->hide();
    auto *all = new QWidget;
    m_sections = new QVBoxLayout(all);
    m_sections->setContentsMargins(0, 0, 0, 0);
    m_sections->addWidget(card);
    m_sections->addStretch(1);
    auto *scroll = new QScrollArea;   // more than fits a small screen
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setAccessibleName(QStringLiteral("Settings"));
    scroll->viewport()->setAutoFillBackground(false);
    scroll->setWidget(all);
    all->setAutoFillBackground(false);   // setWidget turns it on
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->addWidget(scroll);
    connect(m_signIn, &QPushButton::clicked, this, &SettingsPage::signInRequested);
    setServer({});
}

void SettingsPage::addSection(const QString &title, QWidget *content)
{
    auto *card = new QFrame;
    card->setObjectName(QStringLiteral("card"));
    auto *l = new QVBoxLayout(card);
    l->setContentsMargins(16, 14, 16, 14);
    auto *t = new QLabel(QStringLiteral("<b>%1</b>").arg(title.toHtmlEscaped()));
    l->addWidget(t);
    l->addWidget(content);
    m_sections->insertWidget(m_sections->count() - 1, card);   // before the trailing stretch
}

void SettingsPage::setServer(const QUrl &url)
{
    m_server->setText(url.isEmpty() ? QStringLiteral("None yet") : url.toString());
}

void SettingsPage::showResult(const QString &error)
{
    ui_style::Callout::apply(m_result, error.isEmpty() ? ui_style::Tone::Success : ui_style::Tone::Danger);
    m_result->setText(error.isEmpty() ? QStringLiteral("Connected.") : error);
    m_result->show();
}

} // namespace updraft::fleet_ui
