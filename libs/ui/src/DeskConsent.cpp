#include "updraft/ui/DeskConsent.h"

#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/Theme.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QVBoxLayout>

namespace updraft::ui {

QString DeskConsent::questionText(const Ask &a)
{
    if (!a.macro.isEmpty()) return tr("Let the macro “%1” run on this computer?").arg(a.macro);
    return a.control ? tr("Let someone see and control this screen?") : tr("Let someone see this screen?");
}

// Who asks, no more surely than it is known.
QString DeskConsent::askerText(const Ask &a)
{
    if (!a.signer.isEmpty()) return tr("Asked by %1. This computer checked their signature.").arg(a.signer);
    if (a.signedByFleet) return tr("Asked by someone using this fleet's signing key, who gives the name “%1”. The name is not verified.").arg(a.name);
    return tr("Asked by a program running under your account, which gives the name “%1”. It may be your fleet's agent, but that cannot be verified: "
              "allow it only if you expect it.").arg(a.name);
}

QString DeskConsent::detailText(const Ask &a)
{
    QStringList lines{askerText(a)};
    if (!a.macro.isEmpty()) {
        lines << tr("It moves the mouse and types by itself: %1, about %2.").arg(counted(a.steps, tr("one step"), tr("%1 steps")), counted(a.seconds, tr("one second"), tr("%1 seconds")));
        lines << (a.pausesForYou ? tr("It pauses when you use the mouse or keyboard.")
                                 : tr("Using your mouse does not pause it here: press End in the banner to stop it."));
    } else {
        lines << tr("They see everything on it, for up to %1.").arg(counted(a.minutes, tr("one minute"), tr("%1 minutes")));
        if (a.control) lines << tr("They can also move the mouse and type.");
        lines << tr("A banner stays on screen all the time. Press End in it to stop.");
    }
    if (a.desktopAsksToo) lines << tr("Your desktop will ask as well, and lets you choose the screen.");
    return lines.join(QLatin1Char('\n'));
}

DeskConsent::DeskConsent(const Ask &ask, int answerSeconds, QWidget *parent)
    : QDialog(parent, Qt::Dialog | Qt::WindowStaysOnTopHint), m_question(new QLabel(questionText(ask))), m_details(new QLabel(detailText(ask))),
      m_countdown(new QLabel), m_allow(new QPushButton(tr("Allow"))), m_deny(new QPushButton(tr("Deny"))), m_left(answerSeconds)
{
    setWindowTitle(ask.macro.isEmpty() ? tr("Share your screen?") : tr("Let a macro run?"));
    setStyleSheet(ui_style::styleSheet(palette()));
    for (QLabel *l : {m_question, m_details}) {
        l->setTextFormat(Qt::PlainText);   // the name comes from outside
        l->setWordWrap(true);
    }
    QFont f = m_question->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * 1.2);
    m_question->setFont(f);
    m_countdown->setProperty("muted", true);

    auto *mark = new QLabel;
    mark->setPixmap(ui_style::glyphPixmap(ui_style::Glyph::Computer, 36, ui_style::toneColor(ui_style::Tone::Accent, palette()), devicePixelRatioF()));
    auto *text = new QVBoxLayout;
    text->addWidget(m_question);
    text->addWidget(m_details);
    auto *top = new QHBoxLayout;
    top->setSpacing(16);
    top->addWidget(mark, 0, Qt::AlignTop);
    top->addLayout(text, 1);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_countdown, 1);
    buttons->addWidget(m_deny);
    buttons->addWidget(m_allow);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 20, 20, 16);
    root->setSpacing(18);
    root->addLayout(top);
    root->addLayout(buttons);
    fitText();

    m_allow->setAccessibleName(tr("Allow"));
    m_deny->setAccessibleName(tr("Deny"));
    m_allow->setAutoDefault(false);   // Return, pressed while typing elsewhere, must never mean yes
    m_deny->setDefault(true);
    m_deny->setFocus();
    connect(m_allow, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_deny, &QPushButton::clicked, this, &QDialog::reject);
    connect(&m_timer, &QTimer::timeout, this, [this] { --m_left; count(); });
    m_timer.start(1000);
    count();
}

// Wrapped text needs its height told: a dialog sizes itself for a label's own idea of its width, and would cut the rest.
void DeskConsent::fitText()
{
    constexpr int kWidth = 520;
    setFixedWidth(kWidth);
    layout()->activate();
    setMinimumHeight(layout()->totalHeightForWidth(kWidth));
    adjustSize();
}

void DeskConsent::changeEvent(QEvent *e)
{
    QDialog::changeEvent(e);
    if (e->type() == QEvent::PaletteChange) setStyleSheet(ui_style::styleSheet(palette()));
    if (e->type() == QEvent::FontChange && layout()) fitText();
}

void DeskConsent::count()
{
    m_countdown->setText(tr("Denied automatically in %1").arg(counted(std::max(0, m_left), tr("one second"), tr("%1 seconds"))));
    if (m_left <= 0) reject();
}

} // namespace updraft::ui
