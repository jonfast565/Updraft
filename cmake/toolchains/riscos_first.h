/* Included before every C++ file for RISC OS: UnixLib's <sys/types.h> makes macros of two ordinary names, which base::Version uses. */
#include <sys/types.h>
#undef major
#undef minor
#undef makedev
