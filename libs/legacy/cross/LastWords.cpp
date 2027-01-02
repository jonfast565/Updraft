#include "LastWords.h"

#include <cxxabi.h>
#include <typeinfo>

namespace updraft::legacy
{

std::string LastWords::why()
{
    const std::type_info* kind = abi::__cxa_current_exception_type();

    return kind ? kind->name() : "an error it did not expect";
}

} // namespace updraft::legacy
