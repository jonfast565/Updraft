#include "updraft/packager_ui/KeyField.h"

#include <QAbstractButton>
#include <QDialog>
#include <QMessageBox>
#include <QVBoxLayout>

namespace updraft::packager_ui {

using keys::KeyRef;
using keys::KeyRing;

KeyField::KeyField(keys::Role role, QLineEdit *edit, QWidget *chooser, QWidget *parent)
    : QWidget(parent), m_role(role), m_edit(edit), m_chooser(chooser), m_row(new QHBoxLayout), m_saved(new QLabel(QStringLiteral("Key saved on this computer"))), m_note(new QLabel),
      m_other(new QPushButton), m_remember(new QCheckBox(QStringLiteral("Remember on this computer")))
{
    m_saved->setProperty("muted", true);
    m_note->setWordWrap(true);
    m_note->setTextFormat(Qt::PlainText);
    m_note->setAccessibleName(QStringLiteral("Why the saved key is not used"));
    m_other->setAutoDefault(false);
    m_remember->setChecked(KeyRing::shared().lasting());
    m_remember->setToolTip(QString::fromStdString(KeyRing::shared().where()));
    m_row->addWidget(m_saved, 1);
    m_row->addWidget(m_chooser, 1);
    m_row->addWidget(m_other);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_note);
    l->addLayout(m_row);
    l->addWidget(m_remember);
    connect(m_edit, &QLineEdit::textChanged, this, &KeyField::changed);
    connect(m_other, &QPushButton::clicked, this, &KeyField::switchOver);
    refresh();
}

KeyRef KeyField::key() const { return m_useSaved ? KeyRef::saved(m_role) : KeyRef::file(m_edit->text().trimmed().toStdString()); }

// Between the saved key and a file. Going back to the saved one asks the system for it once more.
void KeyField::switchOver()
{
    m_wantsFile = m_useSaved;
    if (!m_wantsFile) KeyRing::shared().askAgain();
    if (m_wantsFile) m_edit->clear();   // a path from before is not "another key"
    refresh();
    takeFocus();
}

void KeyField::takeFocus()
{
    auto *choose = m_useSaved ? nullptr : m_chooser->findChild<QAbstractButton *>();
    (choose ? choose : m_other)->setFocus();
}

void KeyField::refresh()
{
    const bool there = KeyRing::shared().signer(m_role).has_value();
    const std::string problem = there ? KeyRing::shared().problem(m_role) : std::string();
    m_useSaved = there && !m_wantsFile && problem.empty();
    m_saved->setVisible(m_useSaved);
    m_chooser->setVisible(!m_useSaved);
    m_other->setVisible(there);
    m_other->setText(m_useSaved ? QStringLiteral("Use another key…") : QStringLiteral("Use the saved key"));
    m_note->setText(QString::fromStdString(problem));
    m_note->setVisible(!m_useSaved && !problem.empty());
    m_remember->setVisible(!there && KeyRing::shared().lasting());   // one that is saved is replaced in Settings, not in passing
    emit changed();
}

void KeyField::showEvent(QShowEvent *e)
{
    QWidget::showEvent(e);
    refresh();   // another window may have saved one meanwhile
    auto *dialog = qobject_cast<QDialog *>(window());
    if (!dialog || std::exchange(m_followsDialog, true)) return;
    connect(dialog, &QDialog::accepted, this, &KeyField::remember);
}

void KeyField::remember()
{
    KeyRing &ring = KeyRing::shared();
    if (m_useSaved || !m_remember->isChecked() || !ring.lasting() || ring.signer(m_role)) return;
    const auto key = keys::SigningKey::load(this->key());
    if (this->key().none() || !key.ok()) return;   // whoever signs with it says so
    std::string why;
    if (!ring.add(key.key, m_role, &why)) QMessageBox::warning(window(), QStringLiteral("Signing key"), QString::fromStdString(why));
}

} // namespace updraft::packager_ui
