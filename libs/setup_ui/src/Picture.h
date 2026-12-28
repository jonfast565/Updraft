// +--------------------------------------------------------------------------------------------------+
// | File:        Picture.h                                                                           |
// | Description: The publisher's pictures come with the package.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup/SetupSession.h"
#include "updraft/setup_ui/SetupWords.h"

#include <QDesktopServices>
#include <QFileDialog>
#include <QHash>
#include <QImage>
#include <QtQml/qqmlregistration.h>

namespace updraft::setup_ui
{

// The publisher's pictures come with the package.
class Picture
{
public:
    static QImage of(const setup::SetupSession& s, const std::string& name)
    {
        const std::string file = s.payloadFile(name);

        return file.empty() ? QImage() : QImage(SetupWords::q(file));
    }
};

} // namespace updraft::setup_ui
