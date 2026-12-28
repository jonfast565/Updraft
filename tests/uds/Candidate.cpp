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
    Candidate candidate;

    if (!r["program"].isString())
    {
        return candidate;
    }

    const Replay replay = Replay::prepare(r, trees, c);
    std::string text = r["program"].asString();

    candidate.key = base::Crypto::sha256Hex(r["target"].asString() + "\n" + text + "\n" + r["payloadTree"].dump());
    candidate.payload = replay.options.payloadDir;
    candidate.includeRoot = replay.options.includeRoot;

    std::string filled = ::updraft::base::Text::replaceAll(
        ::updraft::base::Text::replaceAll(text, "@PAY@", candidate.payload), "@INC@", candidate.includeRoot);

    candidate.program = uds::Program::parse(filled);

    if (candidate.program && !Eligible::program(*candidate.program))
    {
        candidate.program.reset();
    }

    return candidate;
}

Candidate Candidate::ofScript(const std::string& source, const std::string& target)
{
    Candidate candidate;
    uds::CompileOptions options;
    options.target = *uds::Target::parse(target);
    const uds::CompileResult result = uds::compileSource("trap.uds", source, options);

    if (!result.program)
    {
        return candidate;
    }

    candidate.key = base::Crypto::sha256Hex("trap\n" + target + "\n" + result.program->dump());

    if (Eligible::program(*result.program))
    {
        candidate.program = result.program;
    }

    return candidate;
}
