#include "updraft/ide_ui/WizardFrame.h"

#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/Theme.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace updraft::ide_ui {

WizardFrame::WizardFrame(QLineEdit *heading, QWidget *content, QWidget *parent) : QFrame(parent), m_bar(new QLabel)
{
    setObjectName(QStringLiteral("desk"));
    setAccessibleName(QStringLiteral("The page in the wizard"));
    auto *window = new QFrame;
    window->setObjectName(QStringLiteral("wizardWindow"));
    auto *l = new QVBoxLayout(window);
    l->setContentsMargins(1, 1, 1, 1);
    l->setSpacing(0);
    l->addWidget(buildBar());
    l->addWidget(buildHeader(heading));
    l->addWidget(content, 1);
    l->addWidget(buildButtons());
    auto *desk = new QVBoxLayout(this);
    desk->setContentsMargins(18, 14, 18, 16);
    desk->addWidget(window);
    restyle();
}

QWidget *WizardFrame::buildBar()
{
    auto *bar = new QFrame;
    bar->setObjectName(QStringLiteral("wizardBar"));
    m_bar->setAlignment(Qt::AlignCenter);
    m_bar->setTextFormat(Qt::PlainText);
    m_bar->setProperty("muted", true);
    auto *l = new QHBoxLayout(bar);
    l->setContentsMargins(10, 5, 10, 5);
    l->setSpacing(6);
    for (int i = 0; i < 3; ++i) {
        auto *dot = new QFrame;
        dot->setObjectName(QStringLiteral("wizardDot"));
        dot->setFixedSize(10, 10);
        l->addWidget(dot);
    }
    l->addWidget(m_bar, 1);
    l->addSpacing(42);   // as wide as the dots, so that the text is in the middle
    return bar;
}

QWidget *WizardFrame::buildHeader(QLineEdit *heading)
{
    heading->setObjectName(QStringLiteral("wizardHeading"));
    auto *header = new QFrame;
    header->setObjectName(QStringLiteral("wizardHeader"));
    auto *logo = new QLabel;
    logo->setPixmap(ui_style::installerMark(30, 2.0));
    logo->setAccessibleName(QStringLiteral("Icon of the program"));
    auto *l = new QHBoxLayout(header);
    l->setContentsMargins(8, 7, 12, 7);
    l->addWidget(heading, 1);
    l->addWidget(logo);
    return header;
}

QWidget *WizardFrame::buildButtons()
{
    auto *foot = new QFrame;
    foot->setObjectName(QStringLiteral("wizardFoot"));
    auto *l = new QHBoxLayout(foot);
    l->setContentsMargins(12, 7, 12, 7);
    l->addStretch(1);
    for (const char *text : {"< Back", "Next >", "Cancel"}) {
        auto *b = new QPushButton(QLatin1String(text));
        if (QLatin1String(text) == QLatin1String("Next >")) b->setObjectName(QStringLiteral("primary"));
        b->setAttribute(Qt::WA_TransparentForMouseEvents);   // part of the picture
        b->setFocusPolicy(Qt::NoFocus);
        l->addWidget(b);
    }
    return foot;
}

void WizardFrame::setProgram(const QString &name) { m_bar->setText(name.isEmpty() ? QStringLiteral("Setup") : QStringLiteral("%1 Setup").arg(name)); }

void WizardFrame::restyle()
{
    m_styling = true;
    const QPalette p = window()->palette();   // its own keeps the colours of the sheet that is there
    const QColor face = p.color(QPalette::Window), text = p.color(QPalette::WindowText), base = p.color(QPalette::Base);
    const bool dark = ui_style::isDark(p);
    const auto c = [](const QColor &color) { return ui_style::css(color); };
    const QColor desk = dark ? ui_style::mix(face, Qt::white, 0.10) : ui_style::mix(face, Qt::black, 0.09);
    const QColor bar = ui_style::mix(face, text, 0.05), line = ui_style::mix(face, text, 0.14);
    setStyleSheet(QStringLiteral("QFrame#desk { background: %1; border: none; border-radius: 10px; }"
                                 "QFrame#wizardWindow { background: %2; border: 1px solid %3; border-radius: 9px; }"
                                 "QFrame#wizardBar { background: %4; border: none; border-top-left-radius: 8px; border-top-right-radius: 8px; }"
                                 "QFrame#wizardDot { background: %5; border: none; border-radius: 5px; }"
                                 "QFrame#wizardHeader { background: %6; border: none; border-bottom: 1px solid %7; }"
                                 "QFrame#wizardFoot { background: transparent; border: none; border-top: 1px solid %7; }"
                                 "QLineEdit#wizardHeading { background: transparent; border: 1px solid transparent; border-radius: 6px; padding: 3px 5px; font-weight: 600; }"
                                 "QLineEdit#wizardHeading:hover { border: 1px solid %3; }"
                                 "QLineEdit#wizardHeading:focus { border: 1px solid %8; }")
                      .arg(c(desk), c(face), c(ui_style::mix(face, text, 0.28)), c(bar), c(ui_style::mix(face, text, 0.28)), c(base), c(line),
                           c(ui_style::toneColor(ui_style::Tone::Accent, p))));
    m_styling = false;
}

void WizardFrame::changeEvent(QEvent *e)
{
    QFrame::changeEvent(e);
    if (e->type() == QEvent::PaletteChange && !m_styling) QTimer::singleShot(0, this, &WizardFrame::restyle);   // the window has its new palette then
}

} // namespace updraft::ide_ui
