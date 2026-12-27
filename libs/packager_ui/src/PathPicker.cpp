#include "updraft/packager_ui/PathPicker.h"

#include <QFileDialog>

namespace updraft::packager_ui
{

PathPicker::Ask PathPicker::native()
{
    return [](For what, const QString& title, const QString& from)
    {
        return what == For::File ? QFileDialog::getOpenFileName(nullptr, title, from)
                                 : QFileDialog::getExistingDirectory(nullptr, title, from);
    };
}

} // namespace updraft::packager_ui
