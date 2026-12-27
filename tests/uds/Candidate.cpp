#include "Candidate.h"

#include "Corpus.h"
#include "Eligible.h"
#include "Replay.h"
#include "Trees.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/CompileResult.h"

#include <doctest/doctest.h>

#include <cmath>
#include <string>

using namespace updraft;
using namespace updraft::test::corpus;

Candidate Candidate::of(const base::Json& r, Trees& trees, const Corpus& c)
{
    Candidate k;

    if (!r["program"].isString())
    {
        return k;
    }

    const Replay p = Replay::prepare(r, trees, c);
    std::string text = r["program"].asString();
    k.key = base::Crypto::sha256Hex(r["target"].asString() + "\n" + text + "\n" + r["payloadTree"].dump());
    k.payload = p.options.payloadDir;
    k.includeRoot = p.options.includeRoot;
    std::string filled = ::updraft::base::Text::replaceAll(::updraft::base::Text::replaceAll(text, "@PAY@", k.payload),
                                                           "@INC@", k.includeRoot);
    k.program = uds::Program::parse(filled);

    if (k.program && !Eligible::program(*k.program))
    {
        k.program.reset();
    }

    return k;
}

Candidate Candidate::ofScript(const std::string& source, const std::string& target)
{
    Candidate k;
    uds::CompileOptions o;
    o.target = *uds::Target::parse(target);
    const uds::CompileResult r = uds::compileSource("trap.uds", source, o);

    if (!r.program)
    {
        return k;
    }

    k.key = base::Crypto::sha256Hex("trap\n" + target + "\n" + r.program->dump());

    if (Eligible::program(*r.program))
    {
        k.program = r.program;
    }

    return k;
}
