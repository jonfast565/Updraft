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

    const auto compiled = uds::compileFile(input, co);

    Common::print(compiled.diagnostics);

    if (!compiled.ok())
    {
        return false;
    }

    program = compiled.program;
    payloadDir = co.payloadDir;
    return true;
}

bool Loaded::unpack(const std::string& input, bool forUninstall)
{
    tmp = std::make_unique<base::ScratchDir>();

    const auto extracted = pkg::Package::extract(input, tmp->path() + "/x");

    if (!extracted)
    {
        std::cerr << "error: " << extracted.error().message << "\n";
        return false;
    }

    const std::string& ir =
        forUninstall && !extracted->uninstallScript.empty() ? extracted->uninstallScript : extracted->installScript;
    std::string text;

    program = uds::Program::parse(ir, &text);

    if (!program)
    {
        std::cerr << "error: package script is invalid: " << text << "\n";
        return false;
    }

    payloadDir = extracted->payloadDir;
    return true;
}
