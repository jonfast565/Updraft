#include "CatalogCommand.h"

#include "CatalogEdit.h"
#include "Question.h"
#include "TokenFile.h"
#include "TrustOption.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Text.h"
#include "updraft/packager/AppPicture.h"
#include "updraft/pictures/IconFiles.h"
#include "updraft/publish/CatalogChanges.h"
#include "updraft/publish/Destination.h"

#include <cstdlib>
#include <iostream>

using namespace updraft;
using base::CommandLine;
using publish::Destination;

CommandLine CatalogCommand::options()
{
    CommandLine line("updraftctl catalog", "The software a fleet offers: catalog.json beside channels.json");

    line.add({ "server", "url", "This fleet server approves and publishes, for an admin who is signed in", "" })
        .add(
        {
            "fleet-token-file", "file", "File (- = standard input) with the token for --server (default: your sign-in)",
            ""
        })
        .add({ "folder", "dir", "Instead: a folder machines get their updates from", "" })
        .add({ "repo", "owner/repo", "Instead: a GitHub repository", "" })
        .add({ "branch", "name", "With --repo", "main" })
        .add(
        {
            "token-file", "file",
            "With --repo: file with a GitHub token, - = standard input (default: $GITHUB_TOKEN, then the saved one)", ""
        })
        .add({ "api", "url", "With --repo: GitHub's address", Destination::kGitHubApi })
        .add({ "message", "text", "With --repo: the commit's message", "" })
        .add({ "path", "path", "Where the policy is; the catalogue lies beside it", "channels.json" })
        .add({ "key", "file", "The key to approve with (default: the one saved on this computer)", "" })
        .add({ "github", "owner/repo", "grant: its releases are there, instead of in the update folder", "" })
        .add({ "vendor-installer", "", "grant: the vendor's own installer may run, not only Updraft packages", "" })
        .add({ "vendor-host", "host", "grant: its downloads may come from here (repeatable)", "", {}, true })
        .add({ "license", "text", "grant: this licence is accepted for the machines (repeatable)", "", {}, true })
        .add(
        {
            "system",
            "manager=name",
            "grant: a package of the operating system, e.g. apt=firefox-esr (repeatable)",
            "",
            {},
            true
        })
        .add(
        {
            "name", "text", "What people see; an empty text takes it away. The same for the options that follow", ""
        })
        .add({ "summary", "text", "One line; also for a collection", "" })
        .add({ "description", "text", "More about it", "" })
        .add({ "publisher", "text", "Who makes it", "" })
        .add({ "homepage", "url", "Its web page", "" })
        .add({ "category", "id", "The category it is in", "" })
        .add(
        {
            "picture", "file", "Its icon: a PNG, .icns or .ico, or taken from a Mac application or Windows program", ""
        })
        .add({ "tags", "a,b", "Words to find it by", "" })
        .add({ "platforms", "a,b", "Only for these, e.g. windows-x64", "" })
        .add({ "audience", "a,b", "Only for these host groups", "" })
        .add({ "listed", "on|off", "People see it (default: on)", "" })
        .add({ "approval", "on|off", "People have to ask for it (default: off)", "" })
        .add({ "removable", "on|off", "People may remove it (default: on)", "" })
        .add(
        {
            "yes", "", "approve-again: don't ask when the catalogue does not verify; you have looked through it", ""
        })
        .add({ "parent", "id", "category: it belongs under this one", "" })
        .positionals(
            1, 4,
            "show | grant PACKAGE | withdraw PACKAGE | set PACKAGE | remove PACKAGE | category ID NAME | remove-category ID | collection ID NAME [PACKAGE,...] | remove-collection ID | expire DAYS|never | approve-again");
    TrustOption::add(&line);
    return line;
}

int CatalogCommand::run(const std::vector<std::string>& args)
{
    CommandLine line = options();

    std::string why;
    if (!line.parse(args, &why))
    {
        return CatalogEdit::usage(why);
    }

    if (line.helpRequested())
    {
        std::cout << line.helpText();
        return CatalogEdit::kOk;
    }

    return CatalogEdit(line).run();
}
