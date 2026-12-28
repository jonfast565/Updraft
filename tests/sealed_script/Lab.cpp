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
    fleet::Command command;
    command.id = "cmd-1";
    command.account = "alex";
    command.serial = 7;
    command.action = fleet::CommandAction::RunScript;
    command.allMachines = true;
    command.issued = base::Time::now();
    command.expires = command.issued + std::chrono::hours(1);
    command.script.interpreter = "sh";
    command.script.body = kSecret;
    command.script.args = { "one" };

    return command;
}

PageReader Lab::reader(bool withKey)
{
    const auto machineKeys = [this](const std::string& m)
    {
        return vouched[m];
    };

    PageReader reader(machineKeys);

    if (withKey)
    {
        REQUIRE(reader.addKey(me.secretKey));
    }

    return reader;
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
