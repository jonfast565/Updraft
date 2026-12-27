#include "Lab.h"

#include "Machine.h"
#include "support/RootText.h"
#include "support/TestLoop.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/model/SealedOutput.h"
#include "updraft/sealed_script/PageReader.h"

#include <cstdio>

using namespace updraft;
using namespace updraft::sealed_script;

fleet::Command Lab::plain() const
{
    fleet::Command c;
    c.id = "cmd-1";
    c.account = "alex";
    c.serial = 7;
    c.action = fleet::CommandAction::RunScript;
    c.allMachines = true;
    c.issued = base::Time::now();
    c.expires = c.issued + std::chrono::hours(1);
    c.script.interpreter = "sh";
    c.script.body = kSecret;
    c.script.args = { "one" };
    return c;
}

PageReader Lab::reader(bool withKey)
{
    const auto machineKeys = [this](const std::string& m)
    {
        return vouched[m];
    };

    PageReader r(machineKeys);

    if (withKey)
    {
        REQUIRE(r.addKey(me.secretKey));
    }

    return r;
}

base::Json Lab::chunk(const Machine& from, std::int64_t seq, const std::string& stream, const std::string& text,
                      const std::string& command) const
{
    const auto sign = [&](std::string_view t)
    {
        return Signature::make(DocumentKind::Output, t, from.key.secretKey)->signature;
    };

    return base::Json()
        .set("seq", seq)
        .set("stream", "sealed")
        .set("data", SealedOutput::seal({ command, from.id, seq }, stream, text, { me.publicKey }, sign,
                                        SealedLetter::random()));
}
