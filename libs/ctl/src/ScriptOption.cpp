#include "ScriptOption.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/script_text/ScriptLanguages.h"
#include "updraft/script_text/ScriptLint.h"
#include "updraft/script_text/ScriptWarning.h"

#include <cstdlib>
#include <iostream>

using namespace updraft;
using fleet::Script;
using fleet::ScriptLanguages;
using By = ScriptLanguages::Detected::By;

bool ScriptOption::read(const base::CommandLine& p, Script* s, std::string* why)
{
    const std::string file = p.value("script");
    const auto body = base::Fs::readFile(file, Script::kMaxBody + 3 + 1, why); // the 3: a byte order mark, taken off

    if (!body)
    {
        *why = "--script: cannot read " + file + ": " + *why;

        return false;
    }

    s->body = ScriptLanguages::withoutBom(*body);

    if (!interpreter(p, s, why))
    {
        return false;
    }

    s->args = p.values("arg");

    if (p.isSet("timeout-min"))
    {
        s->timeoutSec = std::atoi(p.value("timeout-min").c_str()) * 60;
    }

    for (const std::string& spec : p.values("check"))
    {
        const std::size_t found = spec.find(':');
        const std::size_t b = found == std::string::npos ? found : spec.find(':', found + 1);
        const auto kind =
            b == std::string::npos ? std::nullopt : Script::kindFromName(spec.substr(found + 1, b - found - 1));

        if (!kind)
        {
            *why = "--check must be NAME:KIND:VALUE (KIND exit-code, output-contains, file-exists or program)";

            return false;
        }

        s->checks.push_back({ spec.substr(0, found), *kind, spec.substr(b + 1), {} });
    }

    if (s->body.size() != body->size())
    {
        std::cerr << "note: the byte order mark at the start of the file is left out\n";
    }

    std::cerr << "script SHA-256 " << base::Crypto::sha256Hex(s->body) << "\n";

    for (const fleet::ScriptWarning& w : fleet::ScriptLint::check(s->interpreter, s->body))
    {
        std::cerr << "warning: " << w.text << "\n";
    }

    return true;
}

bool ScriptOption::interpreter(const base::CommandLine& p, Script* s, std::string* why)
{
    if (p.isSet("interpreter"))
    {
        s->interpreter = p.value("interpreter");
        return true;
    }

    const auto languages = ScriptLanguages::detect(p.value("script"), s->body);

    if (languages.by == By::UnknownShebang || languages.by == By::UnknownExtension)
    {
        *why = "can't tell the script's language: " + languages.reason() + ". Say it with --interpreter (" +
               base::Text::join(ScriptLanguages::ids(), ", ") + ")";

        return false;
    }

    s->interpreter = languages.id.empty() ? "sh" : languages.id;
    std::cerr << "running it as " << ScriptLanguages::displayName(s->interpreter) << " (" << s->interpreter
              << "): " << languages.reason() << "\n";
    return true;
}

std::string ScriptOption::interpreterHelp(const std::string& verb)
{
    return verb + base::Text::join(ScriptLanguages::ids(), ", ") +
           " (default: by its first line, then its extension, else sh)";
}

int ScriptOption::languages()
{
    std::cout << ScriptLanguages::markdown();
    return 0;
}
