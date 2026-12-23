#include "updraft/packager_ui/DropArea.h"

#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/Theme.h"

#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QMimeData>
#include <QPainter>
#include <QUrl>
#include <QVBoxLayout>

namespace updraft::packager_ui {

namespace {

// The package, in the colour the text has now.
class Emblem : public QWidget {
public:
    Emblem() { setFixedSize(56, 56); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.drawPixmap(0, 0, ui_style::glyphPixmap(ui_style::Glyph::Package, 56, ui_style::mutedText(palette()), devicePixelRatioF()));
    }
};

} // namespace

DropArea::DropArea(QWidget *parent) : QFrame(parent), m_file(new QPushButton(QStringLiteral("Choose file…"))), m_folder(new QPushButton(QStringLiteral("Choose folder…")))
{
    auto *title = new QLabel(QStringLiteral("<b>Drop a file or folder</b>"));
    auto *kinds = new QLabel(QStringLiteral("Installer, disk image, app, archive, script or plain files"));
    kinds->setProperty("muted", true);
    kinds->setWordWrap(true);
    for (QLabel *l : {title, kinds}) l->setAlignment(Qt::AlignCenter);
    m_file->setObjectName(QStringLiteral("primary"));
    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    buttons->addWidget(m_file);
    buttons->addWidget(m_folder);
    buttons->addStretch(1);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(24, 36, 24, 36);
    l->setSpacing(10);
    l->addStretch(1);
    l->addWidget(new Emblem, 0, Qt::AlignHCenter);
    l->addWidget(title);
    l->addWidget(kinds);
    l->addSpacing(8);
    l->addLayout(buttons);
    l->addStretch(1);
    connect(m_file, &QPushButton::clicked, this, [this] { if (const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("File to package")); !p.isEmpty()) emit chosen(p); });
    connect(m_folder, &QPushButton::clicked, this, [this] { if (const QString p = QFileDialog::getExistingDirectory(this, QStringLiteral("Folder to package")); !p.isEmpty()) emit chosen(p); });
}

QString DropArea::pathIn(const QMimeData *data)
{
    const QList<QUrl> urls = data ? data->urls() : QList<QUrl>();
    return urls.size() == 1 && urls.first().isLocalFile() ? urls.first().toLocalFile() : QString();
}

void DropArea::setInviting(bool on)
{
    m_inviting = on;
    update();
}

void DropArea::paintEvent(QPaintEvent *e)
{
    QFrame::paintEvent(e);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor line = m_inviting ? ui_style::toneColor(ui_style::Tone::Accent, palette()) : ui_style::mutedText(palette());
    p.setPen(QPen(line, m_inviting ? 2 : 1.2, Qt::DashLine));
    if (m_inviting) { QColor fill = line; fill.setAlphaF(0.08f); p.setBrush(fill); }
    p.drawRoundedRect(QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5), 10, 10);
}

} // namespace updraft::packager_ui
