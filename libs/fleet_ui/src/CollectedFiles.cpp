#include "updraft/fleet_ui/CollectedFiles.h"

#include "updraft/base/Fs.h"
#include "updraft/bundle/BundleReader.h"
#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/publish/SigningKey.h"
#include "updraft/ui_style/InfoBubble.h"

#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

CollectedFilesDialog::CollectedFilesDialog(const QString &command, const QString &machine, const QByteArray &sealed, QSettings *settings, QWidget *parent)
    : QDialog(parent), m_command(command), m_machine(machine), m_sealed(sealed), m_settings(settings ? settings : new QSettings(this)),
      m_key(DialogParts::field(tr("Signing key file"))), m_target(DialogParts::field(tr("Save as"))), m_save(DialogParts::button(tr("Save"), true)), m_problem(DialogParts::callout())
{
    setWindowTitle(tr("Save collected files"));
    m_key->setText(m_settings->value("desk/keyfile").toString());
    m_target->setText(QDir(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).filePath(QStringLiteral("files-%1.tar").arg(machine.left(12))));
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(tr("Signing key"), chooser(m_key, tr("Choose the signing key file"), false));
    form->addRow(tr("Save as"), chooser(m_target, tr("Choose where to save"), true));
    auto *cancel = DialogParts::button(tr("Cancel"));
    auto *l = new QVBoxLayout(this);
    l->addLayout(ui_style::InfoBubble::beside(DialogParts::text(tr("Only the key that signed the command opens these files.")), tr("Collected files"),
        tr("The machine sealed them to that key, so the fleet server cannot read them. With two signatures it is the first person's key. The files are saved "
           "as one .tar archive. They come from the machine: treat them like any file from outside.")));
    l->addLayout(form);
    l->addWidget(m_problem);
    l->addLayout(DialogParts::right({cancel, m_save}));
    const auto update = [this] {
        DialogParts::say(m_problem, {});   // about what was there before
        m_save->setEnabled(!m_key->text().trimmed().isEmpty() && !m_target->text().trimmed().isEmpty());
    };
    connect(m_key, &QLineEdit::textChanged, this, update);
    connect(m_target, &QLineEdit::textChanged, this, update);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_save, &QPushButton::clicked, this, &CollectedFilesDialog::save);
    update();
    setMinimumWidth(520);
}

QLayout *CollectedFilesDialog::chooser(QLineEdit *field, const QString &name, bool saving)
{
    auto *b = DialogParts::button(tr("Choose…"));
    b->setAccessibleName(name);
    connect(b, &QPushButton::clicked, this, [this, field, name, saving] {
        const QString f = saving ? QFileDialog::getSaveFileName(this, name, field->text(), tr("Archives (*.tar)"), nullptr, QFileDialog::DontConfirmOverwrite)
                                 : QFileDialog::getOpenFileName(this, name);
        if (!f.isEmpty()) field->setText(f);
    });
    auto *row = new QHBoxLayout;
    row->addWidget(field, 1);
    row->addWidget(b);
    return row;
}

void CollectedFilesDialog::save()
{
    const std::string target = m_target->text().trimmed().toStdString();
    if (base::Fs::existsAny(target)) return DialogParts::say(m_problem, tr("There is already a file with that name."));
    const auto key = publish::SigningKey::load(m_key->text().trimmed().toStdString());
    if (!key.ok()) return DialogParts::say(m_problem, QString::fromStdString(key.error));
    const auto b = bundle::BundleReader::open(m_sealed.toStdString(), key.key, m_command.toStdString(), m_machine.toStdString());
    if (!b.ok()) return DialogParts::say(m_problem, QString::fromStdString(b.problem));
    std::string why;
    if (!base::Fs::writeFileAtomic(target, b.tar, base::Fs::Access::Private, &why)) return DialogParts::say(m_problem, QString::fromStdString(why));
    m_settings->setValue("desk/keyfile", m_key->text().trimmed());
    accept();
}

} // namespace updraft::fleet_ui
