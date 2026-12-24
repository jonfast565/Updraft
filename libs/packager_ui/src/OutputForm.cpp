#include "updraft/packager_ui/OutputForm.h"

#include "updraft/publish/PolicyPublisher.h"
#include "updraft/ui_style/InfoBubble.h"

#include <QHBoxLayout>
#include <QSettings>
#include <QStandardPaths>

namespace updraft::packager_ui {

OutputForm::OutputForm(QWidget *parent)
    : QWidget(parent), m_form(new QFormLayout(this)), m_release(new QCheckBox(QStringLiteral("Signed release"))), m_where(new QComboBox), m_repo(new QLineEdit), m_token(new QLineEdit), m_folder(new PathEdit(PathEdit::For::Folder, QStringLiteral("Folder"))),
      m_updates(new PathEdit(PathEdit::For::Folder, QStringLiteral("Update folder"))), m_key(new PathEdit(PathEdit::For::File, QStringLiteral("Signing key"))),
      m_keyField(new KeyField(keys::Role::Releases, m_key->edit(), m_key)), m_notes(new QPlainTextEdit), m_releaseLine(new QWidget), m_api(publish::Destination::kGitHubApi)
{
    m_form->setContentsMargins(0, 0, 0, 0);
    m_form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    m_form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto *line = ui_style::InfoBubble::beside(m_release, QStringLiteral("signed releases"),
                                              QStringLiteral("Signs it with your key and puts it into an update folder, ready to copy to your server, or on GitHub. "
                                                             "Machines get it once a policy names this version. The key never leaves this computer."));
    line->setContentsMargins(0, 0, 0, 0);
    m_releaseLine->setLayout(line);
    m_notes->setAccessibleName(QStringLiteral("What's new"));
    m_notes->setPlaceholderText(QStringLiteral("Optional"));
    m_notes->setTabChangesFocus(true);
    m_notes->setFixedHeight(64);
    m_notes->setObjectName(QStringLiteral("field"));
    m_where->addItems({QStringLiteral("Update folder"), QStringLiteral("GitHub")});
    m_where->setAccessibleName(QStringLiteral("Where the release goes"));
    m_repo->setPlaceholderText(QStringLiteral("acme/app"));
    m_repo->setAccessibleName(QStringLiteral("Repository"));
    m_token->setEchoMode(QLineEdit::Password);
    m_token->setAccessibleName(QStringLiteral("GitHub token"));
    m_folder->setPath(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    m_form->addRow(QString(), m_releaseLine);
    m_form->addRow(QStringLiteral("Save in"), m_folder);
    m_form->addRow(QStringLiteral("Release to"), m_where);
    m_form->addRow(QStringLiteral("Update folder"), m_updates);
    m_form->addRow(QStringLiteral("Repository"), m_repo);
    m_form->addRow(QStringLiteral("GitHub token"), m_token);
    m_form->addRow(QStringLiteral("Signing key"), m_keyField);
    m_form->addRow(QStringLiteral("What's new"), m_notes);
    connect(m_release, &QCheckBox::toggled, this, &OutputForm::showWhatMatters);
    for (PathEdit *e : {m_folder, m_updates}) connect(e, &PathEdit::changed, this, &OutputForm::changed);
    connect(m_where, &QComboBox::currentIndexChanged, this, &OutputForm::showWhatMatters);
    for (QLineEdit *e : {m_repo, m_token}) connect(e, &QLineEdit::textChanged, this, &OutputForm::changed);
    connect(m_keyField, &KeyField::changed, this, &OutputForm::changed);
    showWhatMatters();
}

void OutputForm::showWhatMatters()
{
    m_form->setRowVisible(m_folder, !release());
    for (QWidget *w : std::initializer_list<QWidget *>{m_where, m_keyField, m_notes}) m_form->setRowVisible(w, release());
    m_form->setRowVisible(m_updates, release() && !onGitHub());
    for (QWidget *w : {m_repo, m_token}) m_form->setRowVisible(w, onGitHub());
    m_token->setPlaceholderText(hasToken() ? QStringLiteral("Saved on this computer") : QStringLiteral("Needs write access to the repository"));
    emit changed();
}

bool OutputForm::hasToken() const { return keys::KeyRing::shared().hasGithubToken(m_api); }

QString OutputForm::problem() const
{
    if (onGitHub() && (repo().count(u'/') != 1 || repo().startsWith(u'/') || repo().endsWith(u'/'))) return QStringLiteral("Give the repository as owner/repo");
    if (onGitHub() && token().isEmpty() && !hasToken()) return QStringLiteral("Give a GitHub token");
    if (!onGitHub() && folder().isEmpty()) return release() ? QStringLiteral("Choose the update folder") : QStringLiteral("Choose a folder");
    if (release() && key().none()) return QStringLiteral("Choose your signing key");
    return {};
}

void OutputForm::restore(const QSettings &from)
{
    if (const QString f = from.value(QStringLiteral("packager/folder")).toString(); !f.isEmpty()) m_folder->setPath(f);
    m_updates->setPath(from.value(QStringLiteral("packager/updates")).toString());
    m_where->setCurrentIndex(from.value(QStringLiteral("packager/github")).toBool() ? 1 : 0);
    m_repo->setText(from.value(QStringLiteral("packager/repo")).toString());
    m_key->setPath(from.value(QStringLiteral("packager/key_file")).toString());
    m_release->setChecked(from.value(QStringLiteral("packager/release")).toBool());
}

void OutputForm::remember(QSettings &in) const
{
    in.setValue(QStringLiteral("packager/folder"), m_folder->path());
    in.setValue(QStringLiteral("packager/updates"), m_updates->path());
    in.setValue(QStringLiteral("packager/github"), m_where->currentIndex() == 1);
    in.setValue(QStringLiteral("packager/repo"), repo());
    if (key().isSaved()) in.remove(QStringLiteral("packager/key_file"));
    else in.setValue(QStringLiteral("packager/key_file"), m_key->path());
    in.setValue(QStringLiteral("packager/release"), release());
}

} // namespace updraft::packager_ui
