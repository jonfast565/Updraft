#include "ActivationReader.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/uds/PageIR.h"
#include "updraft/uds/Strings.h"

#include <algorithm>
#include <cstdint>

namespace updraft::uds
{

void ActivationReader::read(const Line& l, const Words& t)
{
    if (m_prog.activation.enabled())
    {
        err(l, "Activation is given twice");
        return;
    }

    ActivationIR a;
    std::vector<std::string> pos;

    if (!activationFlags(l, t, &a, &pos))
    {
        return;
    }

    if (pos.size() != 1)
    {
        err(l,
            "expected: Activation \"https://...\" /page ID /key VAR [/out \"A|B\"] [/timeout S] [/offline allow|deny] [/deactivate auto|URL]");
        return;
    }

    if (T::ieq(a.deactivateUrl, "auto") && !deactivateAuto(l, pos[0], &a))
    {
        return;
    }

    if (!a.deactivateUrl.empty() && !allowedUrl(a.deactivateUrl))
    {
        err(l, "/deactivate must be an https URL (http only for localhost)");
        return;
    }

    if (Strings::hasVariables(pos[0]))
    {
        err(l, t[1], "the activation URL must be literal");
        return;
    }

    const auto url = base::Url::parse(pos[0]);

    if (!url || !allowedUrl(pos[0]))
    {
        err(l, t[1], "the activation URL must be https:// (http only for localhost)");
        return;
    }

    if (a.page.empty() || a.keyVar.empty())
    {
        err(l, "Activation needs /page and /key");
        return;
    }

    for (const std::string& v : a.outVars)
    {
        if (!m_unit.vars.count(v))
        {
            err(l, T::fmt("Activation /out variable '%1' must be declared with Var", { v }));
            return;
        }
    }

    a.url = url->toString();
    m_prog.activation = a;
    m_file = l.file;
    m_line = l.line;
}

bool ActivationReader::activationFlags(const Line& l, const Words& t, ActivationIR* a, std::vector<std::string>* pos)
{
    const auto take = [&](const Word& flag, const std::string& fl, const Word& word)
    {
        if (Strings::hasVariables(word.text))
        {
            err(l, word, T::fmt("Activation %1 must be literal", { fl }));
            return false;
        }

        const FlagResult result = activationFlag(l, fl, word, a);

        if (result == FlagResult::Unknown)
        {
            err(l, flag, T::fmt("unknown Activation flag '%1'", { flag.text }));
        }

        return result == FlagResult::Ok;
    };

    return flagsWithValues(l, t, 1, pos, take);
}

ActivationReader::FlagResult ActivationReader::activationFlag(const Line& l, const std::string& fl, const Word& v,
                                                              ActivationIR* a)
{
    if (fl == "/page")
    {
        a->page = v.text;
    }
    else if (fl == "/key")
    {
        a->keyVar = T::upper(v.text);
    }
    else if (fl == "/out")
    {
        a->outVars = T::splitNonEmpty(T::upper(v.text), '|');
    }
    else if (fl == "/deactivate")
    {
        a->deactivateUrl = v.text; // "auto" is resolved once the URL is known
    }
    else if (fl == "/timeout")
    {
        std::int64_t n = 0;

        if (!base::Text::toInt64(v.text, &n) || n < 1 || n > 120)
        {
            err(l, v, "/timeout must be 1 to 120 seconds");
            return FlagResult::Bad;
        }

        a->timeoutSec = int(n);
    }
    else if (fl == "/offline")
    {
        if (!T::ieq(v.text, "allow") && !T::ieq(v.text, "deny"))
        {
            err(l, v, "/offline must be allow or deny");
            return FlagResult::Bad;
        }

        a->offlineAllowed = T::ieq(v.text, "allow");
    }
    else
    {
        return FlagResult::Unknown;
    }

    return FlagResult::Ok;
}

bool ActivationReader::allowedUrl(const std::string& text)
{
    const auto url = base::Url::parse(text);

    if (!url || url->host().empty())
    {
        return false;
    }

    const bool local = url->host() == "localhost" || url->host() == "127.0.0.1";

    return url->scheme() == "https" || (url->scheme() == "http" && local);
}

bool ActivationReader::deactivateAuto(const Line& l, const std::string& activateUrl, ActivationIR* a)
{
    const auto url = base::Url::parse(activateUrl);

    if (!url || !url->path().ends_with("/activate"))
    {
        err(l, "/deactivate auto needs an activation URL ending in /activate; give the URL instead");
        return false;
    }

    const std::string text = url->toString();
    std::string tail = url->path();

    if (url->hasQuery())
    {
        tail += '?' + url->query();
    }

    if (url->hasFragment())
    {
        tail += '#' + url->fragment();
    }

    const std::string head = text.substr(0, text.size() - tail.size());

    a->deactivateUrl =
        head + url->path().substr(0, url->path().size() - 8) + "deactivate" + tail.substr(url->path().size());
    return true;
}

void ActivationReader::finish()
{
    const ActivationIR& activation = m_prog.activation;

    if (!activation.enabled())
    {
        return;
    }

    const auto fail = [&](const std::string& message)
    {
        m_unit.diags.push_back(m_unit.make(m_file, m_line, 1, Diagnostic::Severity::Error, message));
    };

    const auto isItsPage = [&](const PageIR& page)
    {
        return page.type == "custom" && T::ieq(page.id, activation.page);
    };

    const auto page = std::find_if(m_prog.pages.begin(), m_prog.pages.end(), isItsPage);

    if (page == m_prog.pages.end())
    {
        return fail(T::fmt("Activation: no custom page '%1'", { activation.page }));
    }

    const auto isKey = [&](const FieldIR& field)
    {
        return field.var == activation.keyVar;
    };

    const auto key = std::find_if(page->fields.begin(), page->fields.end(), isKey);

    if (key == page->fields.end())
    {
        return fail(T::fmt("Activation: page '%1' has no field %2", { activation.page, activation.keyVar }));
    }

    if (key->kind != "text")
    {
        fail(T::fmt("Activation /key %1 must be a text field", { activation.keyVar }));
    }
    else if (!key->showIf.empty())
    {
        fail(T::fmt("Activation /key %1 cannot depend on /if", { activation.keyVar }));
    }
    else if (T::has(activation.outVars, activation.keyVar))
    {
        fail("Activation /out cannot overwrite the key");
    }
}

} // namespace updraft::uds
