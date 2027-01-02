#include "ScreenSource.h"

#include "FramebufferSource.h"
#include "ImageSource.h"

namespace updraft::macosx
{

std::unique_ptr<ScreenSource> ScreenSource::here()
{
    if (ImageSource::there())
    {
        return std::make_unique<ImageSource>();
    }

    return std::make_unique<FramebufferSource>();
}

} // namespace updraft::macosx
