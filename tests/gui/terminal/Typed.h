// +--------------------------------------------------------------------------------------------------+
// | File:        Typed.h                                                                             |
// | Description: Collects the bytes a terminal in a test sends as typed.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "TerminalQuickRig.h"

#include <QClipboard>

using namespace updraft;

struct Typed
{
    QByteArray bytes;

    explicit Typed(const TerminalQuickRig& r)
    {
        const auto onTyped = [this](const QByteArray& b)
        {
            bytes += b;
        };

        QObject::connect(r.pane(), &fleet_ui::TerminalPane::typed, r.pane(), onTyped);
    }
};
