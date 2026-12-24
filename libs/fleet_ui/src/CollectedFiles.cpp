#include "updraft/fleet_ui/CollectedFiles.h"

#include "updraft/base/Fs.h"
#include "updraft/bundle/BundleReader.h"
#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/keys/SigningKey.h"
#include "updraft/ui_style/InfoBubble.h"

#include "updraft/fleet/Collect.h"
#include "updraft/fleet_ui/Choices.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QDateTime>
#include <QFileInfo>
#include <QFormLayout>
#include <QImageReader>
#include <QScrollArea>
#include <QStandardPaths>
#include <QTabWidget>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

namespace {
std::vector<std::string> one(const keys::SigningKey &k, std::string *why)
{
    *why = k.error;
    return k.ok() ? std::vector<std::string>{k.key} : std::vector<std::string>();
}
}

std::optional<bundle::BundleReader::Bundle> CollectedFiles::open(const keys::KeyRef &key, QString *why) const
{
    std::string problem;
    const auto keys = key.isSaved() ? keys::KeyRing::shared().openingKeys(&problem) : one(keys::SigningKey::load(key), &problem);
    bundle::BundleReader::Bundle b;
    for (const std::string &k : keys)
        if (b = bundle::BundleReader::open(sealed.toStdString(), k, command.toStdString(), machine.toStdString()); b.ok()) return b;
    *why = QString::fromStdString(keys.empty() ? problem : b.problem);
    return std::nullopt;
}

// They come from a machine, so only the two formats an agent sends are read, and none larger than a screen could be.
CollectedFiles::Pictures CollectedFiles::picturesIn(const bundle::BundleReader::Bundle &b)
{
    Pictures out;
    for (const std::string &path : b.files) {
        const QFileInfo file(QString::fromStdString(path));
        if (file.path() != QLatin1String(fleet::Collect::kPictures) || (file.suffix() != u"png" && file.suffix() != u"ppm")) continue;
        QByteArray bytes = QByteArray::fromStdString(bundle::BundleReader::content(b, path));
        QBuffer buffer(&bytes);
        QImageReader reader(&buffer, file.suffix().toLatin1());
        reader.setAutoDetectImageFormat(false);
        const QSize size = reader.size();
        if (size.isValid() && size.width() <= kMaxSide && size.height() <= kMaxSide)
            if (const QImage image = reader.read(); !image.isNull()) out << std::pair{file.completeBaseName(), image};
    }
    return out;
}

QString CollectedFiles::suggestedPath(const QString &machine)
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).filePath(QStringLiteral("files-%1-%2.tar").arg(machine.left(12), QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))));
}

QString CollectedFiles::save(const bundle::BundleReader::Bundle &b, const QString &path)
{
    std::string why;
    if (base::Fs::existsAny(path.toStdString())) return QCoreApplication::translate("CollectedFiles", "There is already a file with that name.");
    return base::Fs::writeFileAtomic(path.toStdString(), b.tar, base::Fs::Access::Private, &why) ? QString() : QString::fromStdString(why);
}

CollectedFilesDialog::CollectedFilesDialog(const QString &command, const QString &machine, const QByteArray &sealed, QSettings *settings, QWidget *parent)
    : QDialog(parent), m_files{command, machine, sealed}, m_settings(settings ? settings : new QSettings(this)),
      m_key(DialogParts::field(tr("Signing key file"))), m_target(DialogParts::field(tr("Save as"))), m_save(DialogParts::button(tr("Save"), true)), m_show(DialogParts::button(tr("Show pictures"))), m_problem(DialogParts::callout())
{
    setWindowTitle(tr("Save collected files"));
    m_key->setText(m_settings->value("desk/keyfile").toString());
    m_target->setText(CollectedFiles::suggestedPath(machine));
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(tr("Signing key"), m_keyField = FileField::signingKey(m_key));
    form->addRow(tr("Save as"), chooser(m_target, tr("Choose where to save")));
    auto *cancel = DialogParts::button(tr("Cancel"));
    auto *l = new QVBoxLayout(this);
    l->addLayout(ui_style::InfoBubble::beside(DialogParts::text(tr("Only the key that signed the command opens these files.")), tr("Collected files"),
        tr("The machine sealed them to that key, so the fleet server cannot read them. With two signatures it is the first person's key. The files are saved "
           "as one .tar archive. They come from the machine: treat them like any file from outside.")));
    l->addLayout(form);
    l->addWidget(m_problem);
    l->addLayout(DialogParts::right({cancel, m_show, m_save}));
    const auto update = [this] {
        DialogParts::say(m_problem, {});   // about what was there before
        m_save->setEnabled(!m_keyField->key().none() && !m_target->text().trimmed().isEmpty());
    };
    m_show->hide();
    connect(m_show, &QPushButton::clicked, this, &CollectedFilesDialog::showPictures);
    connect(m_keyField, &packager_ui::KeyField::changed, this, update);
    connect(m_target, &QLineEdit::textChanged, this, update);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_save, &QPushButton::clicked, this, &CollectedFilesDialog::save);
    update();
    setMinimumWidth(520);
}

QLayout *CollectedFilesDialog::chooser(QLineEdit *field, const QString &name)
{
    auto *b = DialogParts::button(tr("Choose…"));
    b->setAccessibleName(name);
    connect(b, &QPushButton::clicked, this, [this, field, name] {
        const QString f = QFileDialog::getSaveFileName(this, name, field->text(), tr("Archives (*.tar)"), nullptr, QFileDialog::DontConfirmOverwrite);
        if (!f.isEmpty()) field->setText(f);
    });
    auto *row = new QHBoxLayout;
    row->addWidget(field, 1);
    row->addWidget(b);
    return row;
}

std::optional<bundle::BundleReader::Bundle> CollectedFilesDialog::opened()
{
    QString why;
    auto b = m_files.open(m_keyField->key(), &why);
    if (!b) DialogParts::say(m_problem, why);
    return b;
}

QList<std::pair<QString, QImage>> CollectedFilesDialog::pictures()
{
    const auto b = opened();
    if (!b) return {};
    const auto out = CollectedFiles::picturesIn(*b);
    if (out.isEmpty()) DialogParts::say(m_problem, tr("There is no picture in it."));
    return out;
}

void CollectedFilesDialog::showPictures()
{
    const auto all = pictures();
    if (all.isEmpty()) return;
    m_settings->setValue("desk/keyfile", QString::fromStdString(m_keyField->key().path()));
    QDialog view(this);
    view.setWindowTitle(tr("VM pictures"));
    auto *tabs = new QTabWidget;
    tabs->setAccessibleName(tr("VM pictures"));
    for (const auto &[vm, image] : all) {
        auto *label = new QLabel;
        label->setPixmap(QPixmap::fromImage(image));
        label->setAccessibleName(tr("The screen of %1").arg(vm));
        auto *scroll = new QScrollArea;
        scroll->setWidget(label);
        tabs->addTab(scroll, vm);
    }
    auto *l = new QVBoxLayout(&view);
    l->addWidget(tabs);
    view.resize(all.first().second.size().boundedTo(QSize(1100, 760)) + QSize(60, 90));
    view.exec();
}

void CollectedFilesDialog::save()
{
    const QString target = m_target->text().trimmed();
    if (base::Fs::existsAny(target.toStdString())) return DialogParts::say(m_problem, tr("There is already a file with that name."));
    const auto b = opened();
    if (!b) return;
    if (const QString why = CollectedFiles::save(*b, target); !why.isEmpty()) return DialogParts::say(m_problem, why);
    m_settings->setValue("desk/keyfile", QString::fromStdString(m_keyField->key().path()));
    accept();
}

} // namespace updraft::fleet_ui
