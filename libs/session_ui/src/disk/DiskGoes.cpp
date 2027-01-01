#include "DiskGoes.h"

#include "updraft/files/Names.h"
#include "updraft/files/Places.h"
#include "updraft/session_ui/DiskWords.h"

#include <utility>

namespace updraft::fleet_ui
{

using files::Names;

QVariantList DiskGoes::places(const std::string& system)
{
    QVariantList out;

    for (const std::string& place : files::Places::all())
    {
        if (const std::string path = files::Places::path(place, system); !path.empty())
        {
            out << QVariantMap
            {
                {
                    "text",
                    DiskWords::place(place)
                },
                {
                    "path",
                    QString::fromStdString(path)
                }
            };
        }
    }

    return out;
}

QVariantList DiskGoes::crumbs(std::string path)
{
    QVariantList out;

    while (!path.empty())
    {
        const std::string name = Names::last(path);

        out.prepend(QVariantMap
        {
            { "text", name.empty() ? QString::fromStdString(path) : DiskWords::shown(name) },
            { "path", QString::fromStdString(path) }
        });
        path = Names::folderOf(path);
    }

    return out;
}

} // namespace updraft::fleet_ui
