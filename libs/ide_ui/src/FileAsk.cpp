#include "updraft/ide_ui/FileAsk.h"

#include <QCoreApplication>
#include <QFileDialog>

namespace updraft::ide_ui
{

FileAsk::Ask FileAsk::native()
{
    return [](For what, const QString& title, const QString& from)
    {
        const QString scripts = QCoreApplication::translate("FileAsk", "Installer scripts (*.uds)");

        if (what == For::Folder)
        {
            return QFileDialog::getExistingDirectory(nullptr, title, from);
        }

        if (what == For::Save)
        {
            return QFileDialog::getSaveFileName(nullptr, title, from, scripts); // asks before it replaces one
        }

        return QFileDialog::getOpenFileName(nullptr, title, from,
                                            scripts + QCoreApplication::translate("FileAsk", ";;All files (*)"));
    };
}

} // namespace updraft::ide_ui
