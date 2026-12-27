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
        const auto d = inner(path);
        (*reads)[path] = d;
        return d;
    };
}

void CorpusTap::record(const std::string& name, std::string_view source, const CompileOptions& given,
                       const CompileResult& r) const
{
    if (!CorpusRecorder::active())
    {
        return;
    }

    CorpusRecorder::Compile c;
    c.name = name;
    c.source = std::string(source);
    c.target = given.target.id();
    c.includeRoot = given.includeRoot;
    c.payloadDir = given.payloadDir;
    c.defines = given.defines;
    c.customReader = bool(given.readFile);
    c.reads = *m_reads;

    for (const Diagnostic& d : r.diagnostics)
    {
        c.diagnostics.push_back(d.toString());
    }

    if (r.program)
    {
        c.programJson = r.program->dump();
    }

    CorpusRecorder::record(c);
}

} // namespace updraft::uds
