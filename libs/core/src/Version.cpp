#include "updraft/core/Version.h"

namespace updraft {

Version::Version(int major, int minor, int patch, QStringList pre, QString build)
{
    std::vector<std::string> ids;
    for (const QString &p : pre) ids.push_back(p.toStdString());
    m_v = base::Version(major, minor, patch, std::move(ids), build.toStdString());
}

std::optional<Version> Version::parse(QStringView text)
{
    const auto v = base::Version::parse(text.toString().toStdString());
    if (!v) return std::nullopt;
    return Version(*v);
}

QStringList Version::preRelease() const
{
    QStringList out;
    for (const std::string &p : m_v.preRelease()) out << QString::fromStdString(p);
    return out;
}

std::optional<VersionRange> VersionRange::parse(QStringView text)
{
    const auto r = base::VersionRange::parse(text.toString().toStdString());
    if (!r) return std::nullopt;
    return VersionRange(*r);
}

} // namespace updraft
