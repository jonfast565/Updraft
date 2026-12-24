#include "updraft/fleet_ui/SavedKeysPanel.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/CommandKeys.h"
#include "updraft/keys/SigningKey.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/ui_style/Theme.h"

#include <QFileDialog>
#include <QHeaderView>
#include <QMessageBox>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

using keys::KeyRing;
using keys::Role;
using keys::SavedKey;
using keys::SigningKey;
using keys::State;

namespace {
enum Col { For, Fingerprint, Status, Age, ColCount };
constexpr int kPublicKey = Qt::UserRole;

QString age(const std::string &added)
{
    const auto then = base::Time::parseIso(added);
    if (!then) return QStringLiteral("Not known");
    const auto days = std::chrono::duration_cast<std::chrono::days>(base::Time::now() - *then).count();
    return days < 1 ? QStringLiteral("Today") : days == 1 ? QStringLiteral("1 day") : QStringLiteral("%1 days").arg(days);
}
}

SavedKeysPanel::SavedKeysPanel(QWidget *parent)
    : QWidget(parent), m_table(new QTableWidget(0, ColCount)), m_role(new QComboBox), m_add(new QPushButton(QStringLiteral("Save a key…"))), m_remove(new QPushButton(QStringLiteral("Remove…"))), m_note(new QLabel)
{
    chooseFile = [this] { return QFileDialog::getOpenFileName(this, QStringLiteral("Signing key file")); };
    confirm = [this](const QString &title, const QString &question, const QString &yes) {
        QMessageBox box(QMessageBox::Warning, title, question, QMessageBox::Cancel, window());
        const auto *agree = box.addButton(yes, QMessageBox::DestructiveRole);
        box.setDefaultButton(QMessageBox::Cancel);
        box.exec();
        return box.clickedButton() == agree;
    };
    m_table->setAccessibleName(QStringLiteral("Signing keys saved on this computer"));
    m_table->setHorizontalHeaderLabels({"Signs", "Fingerprint", "Status", "Age"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->setShowGrid(false);
    m_table->setMinimumHeight(110);
    m_table->setMaximumHeight(170);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(Fingerprint, QHeaderView::Stretch);
    m_role->setAccessibleName(QStringLiteral("What the new key signs"));
    m_role->addItem(QStringLiteral("Commands and releases"), int(Role::Commands));
    m_role->addItem(QStringLiteral("Releases only"), int(Role::Releases));
    m_note->setWordWrap(true);
    m_note->setTextFormat(Qt::PlainText);
    m_note->setObjectName(QStringLiteral("callout"));
    m_note->setMargin(8);
    m_note->setAccessibleName(QStringLiteral("About the saved keys"));
    auto *row = new QHBoxLayout;
    row->addWidget(m_role);
    row->addWidget(m_add);
    row->addWidget(m_remove);
    row->addWidget(new ui_style::InfoBubble(QStringLiteral("the saved keys"), QStringLiteral("Kept in %1. Anything running in your account can sign with them while you are logged in. "
        "The file you choose is not changed: keep it somewhere safe and offline. A retired key signs nothing, but still opens what was encrypted for it.").arg(QString::fromStdString(KeyRing::shared().where()))));
    row->addStretch(1);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_table);
    l->addLayout(row);
    l->addWidget(m_note);
    connect(m_add, &QPushButton::clicked, this, &SavedKeysPanel::add);
    connect(m_remove, &QPushButton::clicked, this, &SavedKeysPanel::remove);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] { m_remove->setEnabled(m_table->currentRow() >= 0 && !m_table->selectedItems().isEmpty()); });
    refresh();
}

void SavedKeysPanel::showEvent(QShowEvent *e)
{
    QWidget::showEvent(e);
    refresh();
}

void SavedKeysPanel::say(const QString &text)
{
    ui_style::Callout::apply(m_note, ui_style::Tone::Danger);
    m_note->setText(text);
    m_note->setVisible(!text.isEmpty());
}

void SavedKeysPanel::refresh()
{
    std::string problem;
    const auto saved = KeyRing::shared().all(&problem);
    const bool lasting = KeyRing::shared().lasting();
    m_table->setRowCount(int(saved.size()));
    for (int r = 0; r < int(saved.size()); ++r) {
        const SavedKey &k = saved[std::size_t(r)];
        const std::string fingerprint = fleet::KeyFingerprint::of(k.publicKey);
        const QString texts[] = {k.role == Role::Commands ? QStringLiteral("Commands") : QStringLiteral("Releases"), QString::fromStdString(fleet::KeyFingerprint::shortForm(fingerprint)),
                                 k.state == State::Active ? QStringLiteral("In use") : k.state == State::Next ? QStringLiteral("Next") : QStringLiteral("Retired"), age(k.added)};
        for (int c = 0; c < ColCount; ++c) m_table->setItem(r, c, new QTableWidgetItem(texts[c]));
        m_table->item(r, Fingerprint)->setToolTip(QString::fromStdString(fingerprint));
        m_table->item(r, For)->setData(kPublicKey, QByteArray::fromStdString(k.publicKey));
    }
    m_table->clearSelection();
    m_remove->setEnabled(false);
    m_table->setVisible(!saved.empty());
    m_add->setEnabled(lasting && problem.empty() && !KeyRing::shared().next());   // not in the middle of a change of keys
    m_role->setEnabled(m_add->isEnabled());
    say(!problem.empty() ? QString::fromStdString(problem) : lasting ? QString() : QStringLiteral("This computer has no secret store, so no key can be saved."));
}

// Machines trust the key they were set up with, so taking another by mistake would stop every command.
void SavedKeysPanel::add()
{
    KeyRing &ring = KeyRing::shared();
    const QString file = chooseFile();
    if (file.isEmpty()) return;
    const auto key = SigningKey::load(keys::KeyRef::file(file.toStdString()));
    if (!key.ok()) return say(QString::fromStdString(key.error));
    const std::string pub = SigningKey::publicKeyOf(key.key);
    for (const SavedKey &k : ring.all())
        if (k.role == role() && k.state == State::Active && k.publicKey != pub
            && !confirm(QStringLiteral("Replace the key?"), QStringLiteral("Machines that do not trust the new key will refuse what it signs."), QStringLiteral("Replace"))) return;
    std::string why;
    if (!ring.add(key.key, role(), &why)) return say(QString::fromStdString(why));
    refresh();
    emit changed();
}

void SavedKeysPanel::remove()
{
    const auto *item = m_table->item(m_table->currentRow(), For);
    if (!item) return;
    const std::string pub = item->data(kPublicKey).toByteArray().toStdString();
    if (!confirm(QStringLiteral("Remove the key?"), QStringLiteral("This can't be undone. Without another copy, nobody can update your machines or open what was encrypted for this key."), QStringLiteral("Remove"))) return;
    std::string why;
    if (!KeyRing::shared().remove(pub, &why)) return say(QString::fromStdString(why));
    refresh();
    emit changed();
}

} // namespace updraft::fleet_ui
