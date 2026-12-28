#include "CorpusTap.h"

#include "CorpusRecorder.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/CompileResult.h"

#include <cstdlib>

namespace updraft::uds
{

CorpusTap::CorpusTap(const CompileOptions& o)
    : m_options(o)
{
    if (!CorpusRecorder::active() || !o.readFile)
    {
        return;
    }

    auto reads = m_reads;
    auto inner = o.readFile;

    m_options.readFile = [reads, inner](const std::string& path)
    {
        const auto currentInner = inner(path);

        (*reads)[path] = currentInner;
        return currentInner;
    };
}

void CorpusTap::record(const std::string& name, std::string_view source, const CompileOptions& given,
                       const CompileResult& r) const
{
    if (!CorpusRecorder::active())
    {
        return;
    }

    CorpusRecorder::Compile compile;
    compile.name = name;
    compile.source = std::string(source);
    compile.target = given.target.id();
    compile.includeRoot = given.includeRoot;
    compile.payloadDir = given.payloadDir;
    compile.defines = given.defines;
    compile.customReader = bool(given.readFile);
    compile.reads = *m_reads;

    for (const Diagnostic& d : r.diagnostics)
    {
        compile.diagnostics.push_back(d.toString());
    }

    if (r.program)
    {
        compile.programJson = r.program->dump();
    }

    CorpusRecorder::record(compile);
}

} // namespace updraft::uds
