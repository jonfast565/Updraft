#include "updraft/uds/Preprocessor.h"

#include "Processor.h"
#include "updraft/base/Text.h"
#include "updraft/uds/PreprocessOptions.h"
#include "updraft/uds/PreprocessResult.h"

namespace updraft::uds
{

using base::Text;

bool Preprocessor::isReservedConstant(const std::string& name)
{
    return Processor::reserved().contains(Text::toUtf16(name));
}

PreprocessResult Preprocessor::run(const std::string& mainName, std::string_view mainSource,
                                   const PreprocessOptions& opts)
{
    PreprocessResult result;
    Processor processor(opts, result);

    processor.run(mainName, mainSource);
    return result;
}

} // namespace updraft::uds
