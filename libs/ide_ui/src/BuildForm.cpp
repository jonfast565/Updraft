#include "updraft/ide_ui/BuildForm.h"

#include "updraft/base/Fs.h"
#include "updraft/packager/Packager.h"
#include "updraft/packager/Platforms.h"

#include <QFileInfo>

#include <algorithm>
#include <filesystem>

namespace updraft::ide_ui
{

namespace
{

constexpr const char* kPlatforms[] =
{
    "windows-x64", "windows-arm64", "windows-x86", "macos-arm64", "macos-x64", "linux-x64", "linux-arm64"
};

}

QStringList BuildForm::platforms()
{
    QStringList out;

    for (const char* id : kPlatforms)
    {
        out << QString::fromStdString(packager::Platforms::title(id));
    }

    return out;
}

QString BuildForm::platformId() const
{
    return QLatin1String(kPlatforms[m_platform]);
}

void BuildForm::begin(const ScriptBuild::Script& script, const QString& platform, const QString& folder)
{
    m_script = script;
    m_payload = QString::fromStdString(script.payload);
    m_folder = folder;
    const auto at = std::find_if(std::begin(kPlatforms), std::end(kPlatforms),
                                 [&](const char* id)
                                 {
                                     return platform == QLatin1String(id);
                                 });
    m_platform = at == std::end(kPlatforms) ? 0 : int(at - std::begin(kPlatforms));
    name();
}

// A script may name itself differently on another system.
void BuildForm::name()
{
    m_fileName = QString::fromStdString(ScriptBuild::fileName(m_script, platformId().toStdString()));
    emit changed();
}

ScriptBuild::Script BuildForm::script() const
{
    ScriptBuild::Script s = m_script;
    s.payload = m_payload.trimmed().toStdString();
    return s;
}

void BuildForm::setPayload(const QString& path)
{
    if (path == m_payload)
    {
        return;
    }

    m_payload = path;
    emit changed();
}

void BuildForm::setFolder(const QString& path)
{
    if (path == m_folder)
    {
        return;
    }

    m_folder = path;
    emit changed();
}

void BuildForm::setPlatform(int i)
{
    if (i < 0 || i >= int(std::size(kPlatforms)) || i == m_platform)
    {
        return;
    }

    m_platform = i;
    name();
}

QString BuildForm::payloadProblem() const
{
    const QString path = m_payload.trimmed();

    if (path.isEmpty() || (QFileInfo(path).isDir() && QFileInfo(path).isAbsolute()))
    {
        return {};
    }

    return QFileInfo(path).isAbsolute() ? tr("There is no such folder") : tr("Give a whole path");
}

bool BuildForm::within() const
{
    std::error_code ec;
    const auto files = std::filesystem::weakly_canonical(base::Fs::path(m_payload.trimmed().toStdString()), ec);
    const auto to = std::filesystem::weakly_canonical(base::Fs::path(m_folder.trimmed().toStdString()), ec);
    const auto way = to.lexically_relative(files);
    return !way.empty() && *way.begin() != "..";
}

QString BuildForm::folderProblem() const
{
    if (m_folder.trimmed().isEmpty())
    {
        return {};
    }

    const std::string why = packager::Packager::folderProblem(m_folder.trimmed().toStdString());
    if (!why.empty())
    {
        return QString::fromStdString(why);
    }

    return !m_payload.trimmed().isEmpty() && payloadProblem().isEmpty() && within()
               ? tr("This is inside the files folder")
               : QString();
}

bool BuildForm::replaces() const
{
    return whyNot().isEmpty() && base::Fs::existsAny(file().toStdString());
}

QString BuildForm::whyNot() const
{
    if (m_fileName.isEmpty())
    {
        return tr("The script has problems on this system");
    }

    if (m_payload.trimmed().isEmpty())
    {
        return tr("Choose the files folder");
    }

    if (m_folder.trimmed().isEmpty())
    {
        return tr("Choose where to save");
    }

    return payloadProblem().isEmpty() ? folderProblem() : payloadProblem();
}

void BuildForm::choosePayload()
{
    if (const QString path = m_ask(FileAsk::For::Folder, tr("Files folder"), m_payload); !path.isEmpty())
    {
        setPayload(path);
    }
}

void BuildForm::chooseFolder()
{
    if (const QString path = m_ask(FileAsk::For::Folder, tr("Save in"), m_folder); !path.isEmpty())
    {
        setFolder(path);
    }
}

} // namespace updraft::ide_ui
