#include "updraft/help_ui/HelpFiles.h"

#include <QFile>

// The resources of a library that is linked in: named, so that the linker keeps them.
static void takeHelpFiles()
{
    Q_INIT_RESOURCE(help_files);
}

namespace updraft::help_ui
{

const help::HelpBook& HelpFiles::book()
{
    static const help::HelpBook whole = []
    {
        takeHelpFiles();

        std::string why;
        auto read = help::HelpBook::read(&HelpFiles::file, &why);

        if (!read)
        {
            qFatal("the help: %s", why.c_str()); // our own files, which tst_help reads too
        }

        return std::move(*read);
    }();

    return whole;
}

std::optional<std::string> HelpFiles::file(const std::string& name)
{
    QFile file(QStringLiteral(":/updraft/help/") + QString::fromStdString(name));

    if (!file.open(QIODevice::ReadOnly))
    {
        return {};
    }

    return file.readAll().toStdString();
}

} // namespace updraft::help_ui
