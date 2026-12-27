#include "updraft/qt_convert/QtVersion.h"

namespace updraft
{

QtVersion::QtVersion(int major, int minor, int patch, QStringList pre, QString build)
{
    std::vector<std::string> ids;

    for (const QString& p : pre)
    {
        ids.push_back(p.toStdString());
    }

    m_v = base::Version(major, minor, patch, std::move(ids), build.toStdString());
}

std::optional<QtVersion> QtVersion::parse(QStringView text)
{
    const auto version = base::Version::parse(text.toString().toStdString());

    if (!version)
    {
        return std::nullopt;
    }

    return QtVersion(*version);
}

QStringList QtVersion::preRelease() const
{
    QStringList out;

    for (const std::string& p : m_v.preRelease())
    {
        out << QString::fromStdString(p);
    }

    return out;
}

} // namespace updraft
