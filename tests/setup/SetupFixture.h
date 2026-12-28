// +--------------------------------------------------------------------------------------------------+
// | File:        SetupFixture.h                                                                      |
// | Description: Builds the example installer package for the platform the tests run on.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/Compare.h"
#include "support/Current.h"
#include "support/ListOps.h"
#include "support/Main.h"
#include "support/Rows.h"
#include "support/Skip.h"
#include "support/Suite.h"
#include "support/Sys.h"
#include "support/Teardowns.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "updraft/base/Text.h"
#include "updraft/package/Package.h"
#include "updraft/package/PackageInfo.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Target.h"

#include <string>
#include <vector>

// Builds the example package for the host platform into `outPath`.
inline bool buildHelloPackage(const std::string& outPath, std::string* why)
{
    using namespace updraft;
    const std::string example = std::string(EXAMPLE_DIR);
    uds::CompileOptions co;
#if defined(__APPLE__)
    co.target = *uds::Target::parse(::updraft::test::Sys::cpuArchitecture() == "arm64" ? "macos-arm64" : "macos-x64");
#elif defined(_WIN32)
    co.target = *uds::Target::parse("windows-x64");
#else
    co.target = *uds::Target::parse("linux-x64");
#endif
    co.payloadDir = example + "/payload";
    const auto compiled = uds::compileFile(example + "/hello.uds", co);

    if (!compiled.ok())
    {
        std::vector<std::string> list;

        for (const auto& d : compiled.diagnostics)
        {
            ::updraft::test::ListOps::append(list, { d.toString() });
        }

        *why = ::updraft::base::Text::join(list, std::string(1, '\n'));

        return false;
    }

    pkg::PackageInfo info{ 1, compiled.program->product, compiled.program->version, co.target.id() };
    const auto built = pkg::Package::build((outPath), info, compiled.program->dump(), {}, co.payloadDir);
    if (!built)
    {
        *why = built.error().message;

        return false;
    }

    return true;
}

// Builds a package for the host platform from script text and a payload directory.
inline bool buildPackageFrom(const std::string& script, const std::string& payloadDir, const std::string& outPath,
                             std::string* why)
{
    using namespace updraft;
    uds::CompileOptions co;
#if defined(__APPLE__)
    co.target = *uds::Target::parse(::updraft::test::Sys::cpuArchitecture() == "arm64" ? "macos-arm64" : "macos-x64");
#elif defined(_WIN32)
    co.target = *uds::Target::parse("windows-x64");
#else
    co.target = *uds::Target::parse("linux-x64");
#endif
    co.payloadDir = payloadDir;
    const auto compiled = uds::compileSource("t.uds", script, co);

    if (!compiled.ok())
    {
        std::vector<std::string> list;

        for (const auto& d : compiled.diagnostics)
        {
            ::updraft::test::ListOps::append(list, { d.toString() });
        }

        *why = ::updraft::base::Text::join(list, std::string(1, '\n'));

        return false;
    }

    pkg::PackageInfo info{ 1, compiled.program->product, compiled.program->version, co.target.id() };
    const auto built = pkg::Package::build((outPath), info, compiled.program->dump(), {}, (payloadDir));
    if (!built)
    {
        *why = built.error().message;

        return false;
    }

    return true;
}
