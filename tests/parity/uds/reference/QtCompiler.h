#pragma once
#include "updraft/uds/Compiler.h"

namespace updraft::uds::reference {

// The Qt-bodied compiler, kept to check the std one against (see QtCompiler.cpp).
CompileResult compileSource(const std::string &name, std::string_view source, const CompileOptions &o);

} // namespace updraft::uds::reference
