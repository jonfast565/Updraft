#include "updraft/ui_style/FormDialog.h"

#include "updraft/ui_style/Metrics.h"
#include "updraft/ui_style/Theme.h"

#include <QDialogButtonBox>
#include <QEvent>
#include <QFormLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

namespace updraft::ui_style {

FormDialog::FormDialog(const QString &title, const QString &verb, QWidget *parent)
    : QDialog(parent), m_body(new QVBoxLayout), m_form(new QFormLayout), m_buttons(new QDialogButtonBox(QDialogButtonBox::Cancel)),
      m_accept(m_buttons->addButton(verb, QDialogButtonBox::AcceptRole))
{
    setWindowTitle(title);
    if (parent) setWindowModality(Qt::WindowModal);
    m_accept->setDefault(true);
    m_form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    auto *reason = new Reason;
    m_checks = new FormChecks(m_accept, reason, this);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(Metrics::Page, Metrics::Large, Metrics::Page, Metrics::Large);
    l->setSpacing(Metrics::Medium);
    l->addLayout(m_body);
    l->addLayout(m_form);
    l->addStretch(1);
    l->addWidget(reason);
    l->addWidget(m_buttons);
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    if (!parent) setStyleSheet(ui_style::styleSheet(palette()));   // else the window's, which follows light and dark
}

FieldCheck *FormDialog::addField(const QString &label, QWidget *field, FieldCheck::Check check)
{
    if (field->accessibleName().isEmpty()) field->setAccessibleName(label);
    auto *c = new FieldCheck(field, std::move(check));
    m_form->addRow(label, c);
    return m_checks->add(label, c);
}

void FormDialog::changeEvent(QEvent *e)
{
    QDialog::changeEvent(e);
    if (e->type() != QEvent::PaletteChange || parentWidget()) return;
    const QString sheet = ui_style::styleSheet(palette());
    if (sheet != this->styleSheet()) setStyleSheet(sheet);
}

bool Confirm::lossy(QWidget *parent, const QString &question, const QString &consequence, const QString &verb)
{
    QMessageBox box(QMessageBox::Warning, QString(), question, QMessageBox::NoButton, parent);
    box.setTextFormat(Qt::PlainText);
    box.setInformativeText(consequence);
    QPushButton *go = box.addButton(verb, QMessageBox::DestructiveRole);
    QPushButton *cancel = box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(cancel);
    box.setEscapeButton(cancel);
    if (parent) box.setWindowModality(Qt::WindowModal);
    box.exec();
    return box.clickedButton() == go;
}

CountField::CountField(QWidget *parent) : QWidget(parent), m_words(new QLabel), m_edit(new QLineEdit)
{
    m_words->setWordWrap(true);
    m_edit->setAccessibleName(tr("How many machines this reaches"));
    m_edit->setMaximumWidth(120);
    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_words, 1);
    l->addWidget(m_edit);
    connect(m_edit, &QLineEdit::textChanged, this, &CountField::changed);
    hide();
}

void CountField::ask(int machines)
{
    if (machines != m_count) m_edit->clear();
    m_count = machines;
    m_words->setText(tr("This reaches %1 machines. Type %1 to go on:").arg(machines));
    show();
}

bool CountField::matches() const { return isHidden() || m_edit->text().trimmed() == QString::number(m_count); }

} // namespace updraft::ui_style
