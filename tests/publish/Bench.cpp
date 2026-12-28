#include "Bench.h"

#include "updraft/base/Text.h"
#include "updraft/publish/Destination.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/publish/PolicyFile.h"

using namespace updraft;

Bench::Bench()
{
    pub = with(keys);
    REQUIRE(gh.start());
    gh.requiredToken = "t0ken";
    folder.kind = publish::Destination::Kind::Folder;
    folder.folder = dir.path();
    github.kind = publish::Destination::Kind::GitHub;
    github.repo = "acme/policy";
    github.api = base::Text::trimmed(gh.baseUrl().toString());

    while (github.api.ends_with('/'))
    {
        github.api.pop_back();
    }
}

publish::PolicyFile Bench::next(const publish::PolicyFile& from, const std::string& version) const
{
    auto parsed = publish::PolicyEditor::parse(from.json);

    REQUIRE(parsed);
    REQUIRE(parsed->promote("acme-app", "stable", version).empty());

    const auto result = parsed->finish(keys.secretKey, nullptr);

    REQUIRE(result);
    return { result->json, result->signature };
}
