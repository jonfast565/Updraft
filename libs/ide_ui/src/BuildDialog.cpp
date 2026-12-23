#include "updraft/ide_ui/BuildDialog.h"

#include "updraft/packager/Platforms.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/ui_style/Theme.h"

#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>

namespace updraft::ide_ui {

using packager_ui::PathEdit;

BuildDialog::BuildDialog(const QString &payload, const QString &platform, const QString &folder, QWidget *parent)
    : QDialog(parent), m_payload(new PathEdit(PathEdit::For::Folder, QStringLiteral("Files folder"))), m_folder(new PathEdit(PathEdit::For::Folder, QStringLiteral("Output folder"))),
      m_platform(new QComboBox), m_build(new QPushButton(QStringLiteral("Build"))), m_hint(new QLabel)
{
    setWindowTitle(QStringLiteral("Build package"));
    setStyleSheet(ui_style::styleSheet(palette()));
    m_platform->setAccessibleName(QStringLiteral("System"));
    for (const char *id : {"windows-x64", "windows-arm64", "windows-x86", "macos-arm64", "macos-x64", "linux-x64", "linux-arm64"})
        m_platform->addItem(QString::fromStdString(packager::Platforms::title(id)), QLatin1String(id));
    m_platform->setCurrentIndex(qMax(0, m_platform->findData(platform)));
    m_payload->setPath(payload);
    m_folder->setPath(folder);
    m_payload->setMinimumWidth(420);
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    auto *files = new QWidget;
    auto *line = ui_style::InfoBubble::beside(m_payload, QStringLiteral("the files folder"),
                                              QStringLiteral("The folder with everything your installer brings along. File \"bin\" in the script means bin in this folder. "
                                                             "The whole folder goes into the package."), true);
    line->setContentsMargins(0, 0, 0, 0);
    files->setLayout(line);
    form->addRow(QStringLiteral("Files"), files);
    form->addRow(QStringLiteral("System"), m_platform);
    form->addRow(QStringLiteral("Save in"), m_folder);
    m_hint->setProperty("muted", true);
    m_hint->setAccessibleName(QStringLiteral("What is missing"));
    m_build->setObjectName(QStringLiteral("primary"));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    buttons->addButton(m_build, QDialogButtonBox::AcceptRole);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *foot = new QHBoxLayout;
    foot->addWidget(m_hint, 1);
    foot->addWidget(buttons);
    auto *l = new QVBoxLayout(this);
    l->addLayout(form);
    l->addLayout(foot);
    for (PathEdit *e : {m_payload, m_folder}) connect(e, &PathEdit::changed, this, &BuildDialog::refresh);
    refresh();
}

void BuildDialog::refresh()
{
    const bool files = QFileInfo(this->payload()).isDir(), folder = QFileInfo(this->folder()).isDir();
    m_hint->setText(!files ? QStringLiteral("Choose the files folder") : !folder ? QStringLiteral("Choose where to save") : QString());
    m_build->setEnabled(files && folder);
}

} // namespace updraft::ide_ui
