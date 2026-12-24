#include "updraft/fleet_ui/SettingsPage.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/fleet_ui/Choices.h"
#include "updraft/ui_style/Theme.h"

#include <QFormLayout>
#include <QScrollArea>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

SettingsPage::SettingsPage(QWidget *parent)
    : QWidget(parent), m_servers(new QComboBox), m_url(KnownValues::edit(m_servers, QStringLiteral("Fleet server address"))), m_token(new QLineEdit), m_connect(new QPushButton(QStringLiteral("Connect with the token"))), m_signIn(new QPushButton(QStringLiteral("Sign in…"))), m_result(new QLabel)
{
    m_url->setPlaceholderText(QStringLiteral("https://fleet.example.com"));
    m_token->setPlaceholderText(QStringLiteral("Admin token"));
    m_token->setEchoMode(QLineEdit::Password);
    m_signIn->setObjectName(QStringLiteral("primary"));
    m_result->setWordWrap(true);
    m_result->setObjectName(QStringLiteral("callout"));
    m_result->setMargin(8);
    auto *card = new QFrame;
    card->setObjectName(QStringLiteral("card"));
    auto *form = new QFormLayout(card);
    form->setContentsMargins(16, 14, 16, 14);
    form->addRow(QStringLiteral("Fleet server"), m_servers);
    form->addRow(QString(), m_signIn);
    form->addRow(QStringLiteral("Admin token"), ui_style::InfoBubble::beside(m_token, QStringLiteral("the admin token"), QStringLiteral("Only for servers without accounts. Left empty, the one last used with this server."), true));
    form->addRow(QString(), m_connect);
    form->addRow(QString(), m_result);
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
    connect(m_connect, &QPushButton::clicked, this, [this] { emit connectRequested(QUrl::fromUserInput(m_url->text().trimmed()), m_token->text().toUtf8()); });
    connect(m_signIn, &QPushButton::clicked, this, [this] { emit signInRequested(QUrl::fromUserInput(m_url->text().trimmed())); });
    connect(m_url, &QLineEdit::returnPressed, m_signIn, &QPushButton::click);
    connect(m_token, &QLineEdit::returnPressed, m_connect, &QPushButton::click);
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

void SettingsPage::setServer(const QUrl &url, const QString &token)
{
    KnownValues::offer(m_servers, Recent::list(QStringLiteral("servers")));
    m_url->setText(url.toString());
    m_token->setText(token);
}

void SettingsPage::showResult(const QString &error)
{
    if (error.isEmpty()) Recent::add(QStringLiteral("servers"), m_url->text().trimmed());
    ui_style::Callout::apply(m_result, error.isEmpty() ? ui_style::Tone::Success : ui_style::Tone::Danger);
    m_result->setText(error.isEmpty() ? QStringLiteral("Connected.") : error);
}

} // namespace updraft::fleet_ui
