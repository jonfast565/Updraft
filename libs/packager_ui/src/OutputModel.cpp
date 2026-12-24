#include "updraft/packager_ui/OutputModel.h"

#include "updraft/github/Release.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/packager/Packager.h"
#include "updraft/publish/PolicyPublisher.h"

#include <QDir>
#include <QSettings>
#include <QStandardPaths>

namespace updraft::packager_ui {

using keys::KeyRing;

OutputModel::OutputModel(QObject *parent)
    : QObject(parent), m_key(keys::Role::Releases), m_api(publish::Destination::kGitHubApi), m_folder(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation))
{
    setPick(PathPicker::native());
    connect(&m_key, &KeyModel::changed, this, &OutputModel::changed);
    refresh();
}

void OutputModel::setPick(PathPicker::Ask pick)
{
    m_pick = std::move(pick);
    m_key.setPick([this] { return m_pick(PathPicker::For::File, tr("Signing key file"), {}); });
}

void OutputModel::setGitHub(const std::string &api)
{
    m_api = api;
    refresh();
}

void OutputModel::refresh()
{
    m_tokenSaved = KeyRing::shared().hasGithubToken(m_api);
    m_key.refresh();
}

void OutputModel::chooseFolder()
{
    if (const QString f = m_pick(PathPicker::For::Folder, m_release ? tr("Update folder") : tr("Folder"), folder()); !f.isEmpty()) setFolder(f);
}

// ---- what is wrong with it ----

QString OutputModel::folderProblem() const
{
    return onGitHub() || folder().trimmed().isEmpty() ? QString() : QString::fromStdString(packager::Packager::folderProblem(folder().trimmed().toStdString()));
}

QString OutputModel::repoProblem() const
{
    const bool spaces = std::any_of(m_repo.begin(), m_repo.end(), [](QChar c) { return c.isSpace(); });
    return m_repo.isEmpty() || (!spaces && RepoRef::parse(m_repo.toStdString()).isValid()) ? QString() : tr("Give the repository as owner/repo");
}

QString OutputModel::tokenProblem() const { return m_token.isEmpty() || KeyRing::isToken(m_token.toStdString()) ? QString() : tr("That isn't a token"); }

QString OutputModel::problem() const
{
    if (onGitHub()) {
        if (m_repo.isEmpty()) return tr("Give the repository as owner/repo");
        if (!repoProblem().isEmpty()) return repoProblem();
        if (m_token.isEmpty() && !m_tokenSaved) return tr("Give a GitHub token");
        if (!tokenProblem().isEmpty()) return tokenProblem();
    } else {
        if (folder().trimmed().isEmpty()) return m_release ? tr("Choose the update folder") : tr("Choose a folder");
        if (const QString p = folderProblem(); !p.isEmpty()) return tr("%1: %2").arg(m_release ? tr("Update folder") : tr("Save in"), p);
    }
    return m_release && !m_key.ready() ? tr("Choose your signing key") : QString();
}

// ---- where it goes ----

QString OutputModel::shown(const QString &path)
{
    const QString clean = QDir::cleanPath(path.trimmed()), home = QDir::homePath();
    const bool inside = clean == home || clean.startsWith(home + u'/');
    return QDir::toNativeSeparators(inside ? u'~' + clean.mid(home.size()) : clean);
}

QString OutputModel::destination() const
{
    if (onGitHub()) return tr("Signs and publishes to GitHub %1").arg(m_repo);
    return (m_release ? tr("Signs and saves in %1") : tr("Saves in %1")).arg(shown(folder()));
}

QString OutputModel::saveToken()
{
    if (m_token.isEmpty()) return {};
    std::string why;
    if (!KeyRing::shared().saveGithubToken(m_api, m_token.toStdString(), &why)) return QString::fromStdString(why);
    m_token.clear();
    m_tokenSaved = true;
    emit changed();
    return {};
}

// ---- from one run to the next ----

void OutputModel::restore(const QSettings &from)
{
    if (const QString f = from.value(QStringLiteral("packager/folder")).toString(); !f.isEmpty()) m_folder = f;
    m_updates = from.value(QStringLiteral("packager/updates")).toString();
    m_place = from.value(QStringLiteral("packager/github")).toBool() ? GitHub : UpdateFolder;
    m_repo = from.value(QStringLiteral("packager/repo")).toString();
    m_release = from.value(QStringLiteral("packager/release")).toBool();
    if (const QString file = from.value(QStringLiteral("packager/key_file")).toString(); !file.isEmpty() && !m_key.saved()) m_key.use(file);
    emit changed();
}

void OutputModel::remember(QSettings &in) const
{
    in.setValue(QStringLiteral("packager/folder"), m_folder);
    in.setValue(QStringLiteral("packager/updates"), m_updates);
    in.setValue(QStringLiteral("packager/github"), m_place == GitHub);
    in.setValue(QStringLiteral("packager/repo"), m_repo);
    in.setValue(QStringLiteral("packager/release"), m_release);
    const keys::KeyRef key = m_key.key();
    if (key.isSaved()) in.remove(QStringLiteral("packager/key_file"));
    else if (!key.none()) in.setValue(QStringLiteral("packager/key_file"), QString::fromStdString(key.path()));
}

} // namespace updraft::packager_ui
