#include "updraft/fleet_ui/RolloutSignDialog.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/fleet_ui/Choices.h"
#include "updraft/ui_style/Theme.h"

#include <QDialogButtonBox>
#include <QEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

RolloutSignDialog::RolloutSignDialog(const Text &text, QWidget *parent)
    : QDialog(parent), m_needReason(text.needReason), m_summary(new QLabel(text.summary)), m_key(new QLineEdit), m_reason(new QPlainTextEdit), m_sign(new QPushButton(text.button))
{
    setWindowTitle(text.title);
    setMinimumWidth(520);
    if (!parentWidget()) setStyleSheet(ui_style::styleSheet(palette()));   // else the window's, which follows light and dark
    m_summary->setTextFormat(Qt::PlainText);
    m_summary->setWordWrap(true);
    m_summary->setAccessibleName(QStringLiteral("What will be signed"));
    auto *warning = new QLabel(text.warning);
    warning->setTextFormat(Qt::PlainText);
    warning->setWordWrap(true);
    warning->setAccessibleName(QStringLiteral("Before you sign"));
    m_callout = new QFrame;
    m_callout->setObjectName(QStringLiteral("callout"));
    m_callout->setStyleSheet(ui_style::calloutStyle(ui_style::Tone::Warning, palette()));
    auto *bl = new QVBoxLayout(m_callout);
    bl->addWidget(warning);
    m_callout->setVisible(!text.warning.isEmpty());

    auto *keyRow = FileField::signingKey(m_key);
    keyRow->addWidget(new ui_style::InfoBubble(QStringLiteral("the signing key"), QStringLiteral("Read now, used for this signature only, and not kept.")));
    m_reason->setPlaceholderText(QStringLiteral("Why it is safe to go on (kept in the plan)"));
    m_reason->setAccessibleName(QStringLiteral("Reason for the override"));
    m_reason->setTabChangesFocus(true);
    m_reason->setMaximumHeight(80);
    auto *form = new QFormLayout;
    if (m_needReason) form->addRow(QStringLiteral("Reason"), m_reason);
    else m_reason->setParent(this);
    m_reason->setVisible(m_needReason);
    form->addRow(QStringLiteral("Signing key"), keyRow);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    m_sign->setObjectName(text.needReason ? QString() : QStringLiteral("primary"));
    m_sign->setDefault(true);
    buttons->addButton(m_sign, QDialogButtonBox::AcceptRole);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *l = new QVBoxLayout(this);
    l->addWidget(m_summary);
    l->addWidget(m_callout);
    l->addLayout(form);
    l->addWidget(buttons);
    connect(m_key, &QLineEdit::textChanged, this, &RolloutSignDialog::refresh);
    connect(m_reason, &QPlainTextEdit::textChanged, this, &RolloutSignDialog::refresh);
    (m_needReason ? static_cast<QWidget *>(m_reason) : m_key)->setFocus();
    refresh();
}

void RolloutSignDialog::changeEvent(QEvent *e)
{
    QDialog::changeEvent(e);
    if (e->type() == QEvent::PaletteChange && m_callout) m_callout->setStyleSheet(ui_style::calloutStyle(ui_style::Tone::Warning, palette()));
}

void RolloutSignDialog::refresh() { m_sign->setEnabled(!keyFile().isEmpty() && (!m_needReason || !reason().isEmpty())); }

} // namespace updraft::fleet_ui
