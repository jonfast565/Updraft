#include "updraft/ui/WhatsNewCard.h"

#include "updraft/ui/MainWindow.h"
#include "updraft/ui_style/Metrics.h"

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLocale>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace updraft::ui {

using ui_style::Labels;
using ui_style::Metrics;

WhatsNewCard::WhatsNewCard(QWidget *parent)
    : Card({}, parent), m_title(Labels::section()), m_info(Labels::muted()), m_notes(new QTextBrowser),
      m_now(ui_style::Buttons::primary(new QPushButton(tr("Install now")))), m_later(new QPushButton), m_skip(new QPushButton(tr("Skip this version…")))
{
    m_title->setWordWrap(true);
    m_notes->setObjectName(QStringLiteral("notes"));
    m_notes->setAccessibleName(tr("What's new"));
    m_notes->setOpenLinks(false);              // links go through openLink
    m_notes->setMaximumHeight(170);
    m_notes->setFrameShape(QFrame::NoFrame);
    m_notes->viewport()->setAutoFillBackground(false);
    m_notes->setStyleSheet(QStringLiteral("QTextBrowser#notes { background: transparent; }"));
    m_inWindow = m_laterMenu.addAction(tr("In the next maintenance window"));
    m_atTime = m_laterMenu.addAction(tr("Pick a time…"));
    auto *row = new QHBoxLayout;
    row->setSpacing(Metrics::Small);
    for (QPushButton *b : {m_now, m_later, m_skip}) row->addWidget(b);
    row->addStretch(1);
    body()->addWidget(m_title);
    body()->addWidget(m_info);
    body()->addWidget(m_notes);
    body()->addLayout(row);

    openLink = [](const QUrl &u) { QDesktopServices::openUrl(u); };
    connect(m_notes, &QTextBrowser::anchorClicked, this, &WhatsNewCard::follow);
    connect(m_now, &QPushButton::clicked, this, &WhatsNewCard::installNow);
    connect(m_later, &QPushButton::clicked, this, [this] { if (!m_later->menu()) emit pickTime(); });
    connect(m_inWindow, &QAction::triggered, this, &WhatsNewCard::installInWindow);
    connect(m_atTime, &QAction::triggered, this, &WhatsNewCard::pickTime);
    connect(m_skip, &QPushButton::clicked, this, &WhatsNewCard::skipVersion);
    hide();
}

void WhatsNewCard::follow(const QUrl &link) const
{
    static const QStringList safe{QStringLiteral("http"), QStringLiteral("https"), QStringLiteral("mailto")};
    if (safe.contains(link.scheme().toLower()) && openLink) openLink(link);
}

void WhatsNewCard::present(const ProductView &product, bool hasWindow)
{
    setWords(product);
    setNotes(product.pending().value(u"notes").toString().trimmed());
    setButtons(product.pending(), hasWindow);
    setVisible(true);
}

void WhatsNewCard::setWords(const ProductView &product)
{
    const QJsonObject p = product.pending();
    const QString what = QStringLiteral("%1 %2").arg(product.name(), p.value(u"version").toString()), reason = p.value(u"reason").toString();
    if (reason == u"attended") {   // a vendor installer with its own window: verified, then started by the user
        m_title->setText(tr("%1 needs you to run its installer").arg(what));
        m_info->setText(p.contains(u"launchedAt") ? tr("The installer was started. Updraft cannot see how it ends.")
                                                   : tr("Downloaded and verified. The vendor's installer runs only when you start it."));
        return;
    }
    if (reason == u"in-use") {
        m_title->setText(tr("%1 is ready to install").arg(what));
        m_info->setText(tr("Installs when %1 is closed.").arg(ProductView::openApplication(p)));
        return;
    }
    const QDateTime at = QDateTime::fromString(p.value(u"installAt").toString(), Qt::ISODate);
    const bool inWindow = p.value(u"approved").toBool() && p.value(u"when").toString() == u"window";
    m_title->setText(inWindow ? tr("%1 installs in the next maintenance window").arg(what)
                     : at.isValid() ? tr("%1 installs %2").arg(what, MainWindow::friendlyAt(at)) : tr("%1 is ready to install").arg(what));
    const QString from = p.value(u"from").toString();
    QStringList info{from.isEmpty() ? tr("Downloaded and verified.") : tr("Downloaded and verified; replaces %1.").arg(from)};
    if (const QDateTime force = QDateTime::fromString(p.value(u"forceAt").toString(), Qt::ISODate); force.isValid())
        info << tr("The publisher requires this update: it installs on its own after %1.").arg(QLocale().toString(force, QLocale::ShortFormat));
    m_info->setText(info.join(u' '));
}

// Markdown as rich text. The view never fetches anything: an image is replaced by its description, so none can track.
void WhatsNewCard::setNotes(const QString &markdown)
{
    static const QRegularExpression image(QStringLiteral(R"(!\[([^\]]*)\]\([^)]*\))"));
    if (markdown == m_shown && !m_notes->document()->isEmpty()) return;
    m_shown = markdown;
    if (markdown.isEmpty()) return m_notes->setPlainText(tr("The publisher gave no release notes."));
    m_notes->setMarkdown(QString(markdown).replace(image, QStringLiteral("\\1")));
}

void WhatsNewCard::setButtons(const QJsonObject &p, bool hasWindow)
{
    const QString reason = p.value(u"reason").toString();
    const bool attended = reason == u"attended", inUse = reason == u"in-use";
    const bool inWindow = p.value(u"approved").toBool() && p.value(u"when").toString() == u"window";
    // approved for a time, or released by a schedule: can still be sped up or moved
    m_open = attended || inUse || !p.value(u"approved").toBool() || p.value(u"when").toString() != u"now";
    const bool offersWindow = hasWindow && reason == u"approval" && !inWindow;
    m_later->setText(offersWindow ? tr("Install later") : tr("Install later…"));
    m_later->setMenu(offersWindow ? &m_laterMenu : nullptr);
    m_later->setVisible(!attended && !inUse);
    m_now->setText(!m_open ? tr("Installing…") : attended ? tr("Run installer") : tr("Install now"));
    refreshEnabled();
}

void WhatsNewCard::setBusy(bool busy)
{
    m_busy = busy;
    refreshEnabled();
}

void WhatsNewCard::refreshEnabled()
{
    for (QPushButton *b : {m_now, m_later, m_skip}) b->setEnabled(m_open && !m_busy);
}

} // namespace updraft::ui
