#include "Loaded.h"

#include "Cli.h"
#include "Common.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/package/Package.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>

using namespace updraft;

bool Loaded::load(const Cli& c, const std::string& input, bool forUninstall)
{
    if (input.ends_with(".upkg"))
    {
        return unpack(input, forUninstall);
    }

    uds::CompileOptions co;

    if (!Common::compileOptions(c, &co))
    {
        return false;
    }

    const auto r = uds::compileFile(input, co);
    Common::print(r.diagnostics);

    if (!r.ok())
    {
        return false;
    }

    program = r.program;
    payloadDir = co.payloadDir;
    return true;
}

bool Loaded::unpack(const std::string& input, bool forUninstall)
{
    tmp = std::make_unique<base::ScratchDir>();
    const auto r = pkg::Package::extract(input, tmp->path() + "/x");

    if (!r)
    {
        std::cerr << "error: " << r.error().message << "\n";
        return false;
    }

    const std::string& ir = forUninstall && !r->uninstallScript.empty() ? r->uninstallScript : r->installScript;
    std::string e;
    program = uds::Program::parse(ir, &e);

    if (!program)
    {
        std::cerr << "error: package script is invalid: " << e << "\n";
        return false;
    }

    payloadDir = r->payloadDir;
    return true;
}
