// What Mac OS X before 10.13 lacks in its C++ library, defined as that library does. Built only against the system's
// own.
#include <variant>

#if defined(_LIBCPP_VERSION) && __MAC_OS_X_VERSION_MIN_REQUIRED < 101300
const char* std::bad_variant_access::what() const noexcept
{
    return "bad_variant_access";
}

#endif
