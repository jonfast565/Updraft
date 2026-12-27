// +--------------------------------------------------------------------------------------------------+
// | File:        PipeWireCapture.h                                                                   |
// | Description: The frames of one screen the portal shared, over PipeWire, in shared memory         |
// |              (DMA-BUF is not asked for).                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Fd.h"

#include "updraft/desk/Desktop.h"

#include <functional>
#include <memory>
#include <string>

namespace updraft::desk
{

// The frames of one screen the portal shared, over PipeWire, in shared memory (DMA-BUF is not asked for).
class PipeWireCapture
{
public:
    PipeWireCapture(Desktop::FrameSink sink, std::function<void()> lost);
    ~PipeWireCapture();
    PipeWireCapture(const PipeWireCapture&) = delete;
    PipeWireCapture& operator=(const PipeWireCapture&) = delete;

    // Waits until the screen's size is known. `remote` is the portal's connection.
    bool start(Fd remote, std::uint32_t node, std::string* err);
    int width() const;
    int height() const;

    struct Impl;

private:
    std::unique_ptr<Impl> d;
};

} // namespace updraft::desk
