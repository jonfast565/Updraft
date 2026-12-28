#include "RulesCommand.h"

#include "FleetCommand.h"
#include "FleetProfile.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/Diagnostic.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/RuleParser.h"
#include "updraft/fleet/RuleSchema.h"
#include "updraft/osv/VulnRule.h"

#include <algorithm>
#include <filesystem>
#include <iostream>

using namespace updraft::fleet;
using updraft::base::CommandLine;
using updraft::base::Fs;
using updraft::base::Json;
using updraft::base::Text;
using updraft::osv::Record;
using updraft::osv::VulnRule;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;
constexpr std::int64_t kMaxFile = 64 * 1024 * 1024;
const char* const kUsageText =
    "usage: updraftctl fleet rules check FILE [--json]\n"
    "       updraftctl fleet rules reference\n"
    "       updraftctl fleet rules put FILE --server URL --token-file FILE        (adds the rules, or replaces those with the same id)\n"
    "       updraftctl fleet rules from-osv PATH ... --ecosystem Debian:13 --package SOURCE[=INSTALLED] ... [--group G] [--unfixed]\n"
    "       updraftctl fleet rules from-osv PATH ... --ecosystem npm --product PACKAGE=PRODUCT ...\n";

int fail(const std::string& why, int code = kFail)
{
    std::cerr << "error: " << why << "\n";
    return code;
}

}

int RulesCommand::usage(const std::string& why)
{
    if (!why.empty())
    {
        std::cerr << "error: " << why << "\n";
    }

    std::cerr << kUsageText;
    return kUsage;
}

int RulesCommand::run(const std::vector<std::string>& args)
{
    using Handler = int (*)(const std::vector<std::string>&);

    static const std::map<std::string, Handler> kVerbs
    {
        {
            "check",
            check
        },
        {
            "reference",
            reference
        },
        {
            "put",
            put
        },
        {
            "from-osv",
            fromOsv
        }
    };

    const auto verb = args.empty() ? kVerbs.end() : kVerbs.find(args[0]);

    return verb == kVerbs.end() ? usage() : verb->second({ args.begin() + 1, args.end() });
}

int RulesCommand::reference(const std::vector<std::string>& args)
{
    if (!args.empty())
    {
        return usage();
    }

    std::cout << RuleSchema::markdown();
    return kOk;
}

std::optional<Json> RulesCommand::compiled(const std::string& file)
{
    std::string why;
    const auto text = Fs::readFile(file, 16 * 1024 * 1024, &why);

    if (!text)
    {
        fail("cannot read " + file + ": " + why);
        return std::nullopt;
    }

    const RuleLanguage::Result result = RuleLanguage::parse(*text);

    for (const Diagnostic& d : result.errors)
    {
        std::cerr << file << ":" << d.line << ":" << d.column << ": error: " << d.message << "\n";
    }

    if (!result.ok())
    {
        std::cerr << result.errors.size() << " error(s); nothing was accepted\n";
        return std::nullopt;
    }

    Json list = Json::Array();

    for (const ComplianceRule& rule : result.rules)
    {
        list.push(RuleParser::toJson(rule));
    }

    return list;
}

int RulesCommand::check(const std::vector<std::string>& args)
{
    CommandLine line("updraftctl fleet rules check", "Checks a rule file");

    line.add({ "json", "", "Print the compiled rules as the JSON the server stores", "" }).positionals(1, 1, "FILE");

    std::string why;
    if (!line.parse(args, &why) || line.helpRequested())
    {
        return usage(why);
    }

    const auto rules = compiled(line.positional()[0]);

    if (!rules)
    {
        return kFail;
    }

    if (line.isSet("json"))
    {
        std::cout << Json().set("rules", *rules).dump(2) << "\n";
    }
    else
    {
        std::cout << rules->size() << " rule(s) OK\n";
    }

    return kOk;
}

Json RulesCommand::withKept(Json mine, const Json& old)
{
    for (const char* kept : { "fix", "notice" })
    {
        if (old.contains(kept) && !mine.contains(kept))
        {
            mine.set(kept, old[kept]); // the text of a rule has no word for them
        }
    }

    return mine;
}

Json RulesCommand::merged(const Json& theirs, const Json& mine, int* replaced)
{
    Json out = Json::Array();
    std::map<std::string, const Json*> fresh;

    for (const Json& rule : mine.array())
    {
        fresh[rule["id"].asString()] = &rule;
    }

    for (const Json& old : theirs.array())
    {
        const auto it = fresh.find(old["id"].asString());

        if (it == fresh.end())
        {
            out.push(old);
            continue;
        }

        out.push(withKept(*it->second, old));
        fresh.erase(it);
        ++*replaced;
    }

    for (const Json& rule : mine.array())
    {
        if (fresh.count(rule["id"].asString()))
        {
            out.push(rule);
        }
    }

    return out;
}

int RulesCommand::put(const std::vector<std::string>& args)
{
    CommandLine line("updraftctl fleet rules put", "Sends rules to the fleet server");

    line.add({ "server", "url", "Fleet server base URL", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
        .positionals(1, 1, "FILE");

    std::string why;

    if (!line.parse(args, &why) || line.helpRequested())
    {
        return usage(why);
    }

    FleetProfile::fill(&line);

    if (!line.isSet("server"))
    {
        return usage(why);
    }

    const auto rules = compiled(line.positional()[0]);

    if (!rules)
    {
        return kFail;
    }

    const std::string server = line.value("server");
    const std::string token = FleetCommand::tokenFor(server, line.value("token-file"));

    // as the server sent it: what is cleaned for a terminal would change the scripts of the rules that stay
    const auto now = FleetCommand::callRaw(server, token, "GET", "/admin/rules", {}, &why);

    if (!now)
    {
        return fail(why);
    }

    if (!(*now)["rules"].isArray())
    {
        return fail("the server did not send its rules");
    }

    int replaced = 0;
    const Json all = merged((*now)["rules"], *rules, &replaced);

    if (!FleetCommand::callRaw(server, token, "PUT", "/admin/rules", Json().set("rules", all).dump(), &why))
    {
        return fail(why);
    }

    std::cout << (rules->size() - std::size_t(replaced)) << " rule(s) added, " << replaced
              << " replaced; the server has " << all.size() << "\n";
    return kOk;
}

bool RulesCommand::readFile(const std::string& path, const std::vector<std::string>& packages,
                            std::map<std::string, Record>* out, std::string* why)
{
    const auto text = Fs::readFile(path, kMaxFile, why);

    if (!text)
    {
        *why = "cannot read " + path + ": " + *why;

        return false;
    }

    // a distribution's folder holds tens of thousands of records: read only those that hold a name. "/" may be written
    // "\/"
    const auto names = [&](const std::string& p)
    {
        return p.find('/') != std::string::npos || Text::contains(*text, p) || Text::contains(*text, "\"*\"");
    };

    if (std::ranges::none_of(packages, names))
    {
        return true;
    }

    auto records = Record::parse(*text, why);

    if (!records)
    {
        *why = path + ": " + *why;

        return false;
    }

    for (Record& r : *records)
    {
        const auto have = out->find(r.id);
        if (have != out->end() &&
            *updraft::base::Time::parseIso(have->second.modified) >= *updraft::base::Time::parseIso(r.modified))
        {
            continue;
        }

        std::string id = r.id;

        out->insert_or_assign(std::move(id), std::move(r));
    }

    return true;
}

bool RulesCommand::readFolder(const std::string& path, const std::vector<std::string>& packages,
                              std::map<std::string, Record>* out, std::string* why)
{
    namespace fs = std::filesystem;

    std::error_code ec;
    std::size_t files = 0;

    for (fs::directory_iterator it(Fs::path(path), ec), end; !ec && it != end; it.increment(ec))
    {
        const std::string file = Fs::utf8(it->path());

        if (!file.ends_with(".json"))
        {
            continue;
        }

        ++files;

        if (!readFile(file, packages, out, why))
        {
            return false;
        }
    }

    if (ec)
    {
        *why = "cannot read " + path + ": " + ec.message();

        return false;
    }

    if (files == 0)
    {
        *why = path + " has no .json files";

        return false;
    }

    return true;
}

bool RulesCommand::readRecords(const std::vector<std::string>& paths, const std::vector<std::string>& packages,
                               std::map<std::string, Record>* out, std::string* why)
{
    namespace fs = std::filesystem;

    for (const std::string& path : paths)
    {
        if (Text::lower(path).ends_with(".zip"))
        {
            *why = path + ": unpack it first and name the folder";

            return false;
        }

        std::error_code ec;
        const bool isRead = fs::is_directory(Fs::path(path), ec) ? readFolder(path, packages, out, why)
                                                                 : readFile(path, packages, out, why);
        if (!isRead)
        {
            return false;
        }
    }

    return true;
}

CommandLine RulesCommand::osvOptions()
{
    CommandLine line("updraftctl fleet rules from-osv",
                     "Rules for versions with known vulnerabilities, from downloaded OSV records");

    line.add(
    {
        "ecosystem", "name",
        "The records' ecosystem, with the release for a distribution: Debian:13, Ubuntu:24.04:LTS, npm", ""
    })
        .add(
        {
            "package",
            "source[=installed]",
            "An OS package: its name in the records, and the installed package's when that differs (repeatable)",
            "",
            {},
            true
        })
        .add(
        {
            "product",
            "package=product",
            "A product the agents manage, by its name in the records (repeatable)",
            "",
            {},
            true
        })
        .add({ "group", "group", "Only machines in this host group", "" })
        .add({ "unfixed", "", "Also fail versions with a vulnerability nobody has fixed", "" })
        .positionals(1, 1000, "FILE-OR-FOLDER ...");
    return line;
}

bool RulesCommand::addSubjects(const CommandLine& line, bool product, std::vector<VulnRule::Subject>* subjects)
{
    for (const std::string& given : line.values(product ? "product" : "package"))
    {
        const std::size_t eq = given.rfind('=');

        if (product && eq == std::string::npos)
        {
            return false;
        }

        subjects->push_back(
        {
            line.value("ecosystem"), given.substr(0, eq), eq == std::string::npos ? given : given.substr(eq + 1),
            product, line.value("group"), line.isSet("unfixed")
        });
    }

    return true;
}

std::vector<Record> RulesCommand::takeAll(std::map<std::string, Record>* found, std::string* newest)
{
    std::vector<Record> records;

    for (auto& [id, record] : *found)
    {
        if (newest->empty() ||
            *updraft::base::Time::parseIso(*newest) < *updraft::base::Time::parseIso(record.modified))
        {
            *newest = record.modified;
        }

        records.push_back(std::move(record));
    }

    return records;
}

int RulesCommand::fromOsv(const std::vector<std::string>& args)
{
    CommandLine line = osvOptions();
    std::string why;

    if (!line.parse(args, &why) || line.helpRequested())
    {
        return usage(why);
    }

    std::vector<VulnRule::Subject> subjects;

    if (!addSubjects(line, false, &subjects) || !addSubjects(line, true, &subjects))
    {
        return usage("--product needs PACKAGE=PRODUCT");
    }

    if (subjects.empty() || line.value("ecosystem").empty())
    {
        return usage("from-osv needs --ecosystem and at least one --package or --product");
    }

    std::vector<std::string> packages;

    for (const VulnRule::Subject& subject : subjects)
    {
        packages.push_back(subject.package);
    }

    std::map<std::string, Record> found;

    if (!readRecords(line.positional(), packages, &found, &why))
    {
        return fail(why);
    }

    std::string newest;
    const std::vector<Record> records = takeAll(&found, &newest);
    std::string text;
    std::string notes;

    for (const VulnRule::Subject& subject : subjects)
    {
        const VulnRule::Result result = VulnRule::make(subject, records);

        if (!result.ok())
        {
            return fail(result.problem);
        }

        text += result.text;
        notes += result.note;
    }

    std::cerr << notes;

    if (text.empty())
    {
        return fail("there is no rule to write");
    }

    const auto whole = RuleLanguage::parse(text); // two subjects may have made the same rule
    if (!whole.ok())
    {
        return fail(whole.errors.front().message);
    }

    std::cout << "# From OSV records, the newest of "
              << updraft::base::Time::toIso(*updraft::base::Time::parseIso(newest)) << "\n"
              << text;
    return kOk;
}
