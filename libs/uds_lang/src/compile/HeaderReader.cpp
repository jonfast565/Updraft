#include "HeaderReader.h"

#include "../Names.h"
#include "../Patterns.h"
#include "../PayloadDisk.h"
#include "updraft/base/Version.h"
#include "updraft/uds/OpTable.h"
#include "updraft/uds/Strings.h"

#include <cstdint>

namespace updraft::uds
{

void HeaderReader::read(const Line& l, Words t, const std::string& lc, const std::string& suffixOs)
{
    if (const auto found = handlers().find(lc); found != handlers().end())
    {
        (this->*found->second)(l, t, lc, suffixOs);
        return;
    }

    if (OpTable::find(lc) || lc == "goto" || lc == "call" || lc == "return" || lc == "abort" || lc == "quit" ||
        lc == "file")
    {
        err(l, t[0], T::fmt("command '%1' must be inside a Section or Function", { t[0].text }));
    }
    else
    {
        err(l, t[0], T::fmt("unknown command '%1'", { t[0].text }));
    }
}

const std::map<std::string, HeaderReader::Handler>& HeaderReader::handlers()
{
    static const std::map<std::string, Handler> all =
    {
        {
            "product",
            &HeaderReader::product
        },
        {
            "name",
            &HeaderReader::name
        },
        {
            "version",
            &HeaderReader::version
        },
        {
            "installdir",
            &HeaderReader::installDir
        },
        {
            "requestexecutionlevel",
            &HeaderReader::execLevel
        },
        {
            "wizardicon",
            &HeaderReader::wizardArt
        },
        {
            "wizardimage",
            &HeaderReader::wizardArt
        },
        {
            "macbundleid",
            &HeaderReader::bundleId
        },
        {
            "wizardcolor",
            &HeaderReader::color
        },
        {
            "activation",
            &HeaderReader::activation
        },
        {
            "requires",
            &HeaderReader::requirement
        },
        {
            "var",
            &HeaderReader::var
        },
        {
            "langstring",
            &HeaderReader::langString
        },
        {
            "pageend",
            &HeaderReader::pageEnd
        },
        {
            "field",
            &HeaderReader::field
        },
        {
            "page",
            &HeaderReader::page
        }
    };

    return all;
}

bool HeaderReader::need(const Line& l, const Words& t, std::size_t n)
{
    if (t.size() == n + 1)
    {
        return true;
    }

    err(l, T::fmt("%1 expects %2 argument(s)", { t[0].text, T::num(std::int64_t(n)) }));
    return false;
}

void HeaderReader::product(const Line& l, Words& t, const std::string&, const std::string&)
{
    if (!need(l, t, 1))
    {
        return;
    }

    if (!Names::ascii(t[1].text, true, "", "._-"))
    {
        err(l, t[1], T::fmt("invalid product id '%1'", { t[1].text }));
        return;
    }

    m_prog.product = t[1].text;
}

void HeaderReader::version(const Line& l, Words& t, const std::string&, const std::string&)
{
    if (!need(l, t, 1))
    {
        return;
    }

    if (!base::Version::parse(t[1].text))
    {
        err(l, t[1], T::fmt("'%1' is not a valid semantic version", { t[1].text }));
        return;
    }

    m_prog.version = t[1].text;
}

void HeaderReader::installDir(const Line& l, Words& t, const std::string&, const std::string& suffixOs)
{
    if (!need(l, t, 1) || !checkString(l, t[1], t[1].text))
    {
        return;
    }

    if (suffixOs.empty())
    {
        m_anyDir = t[1].text;
    }
    else if (suffixOs == m_unit.targetOs)
    {
        m_ownDir = t[1].text;
    }
}

void HeaderReader::execLevel(const Line& l, Words& t, const std::string&, const std::string&)
{
    if (!need(l, t, 1))
    {
        return;
    }

    const std::string lower = T::lower(t[1].text);

    if (lower != "admin" && lower != "user")
    {
        err(l, t[1], "RequestExecutionLevel must be 'admin' or 'user'");
        return;
    }

    m_prog.execLevel = lower;
}

void HeaderReader::wizardArt(const Line& l, Words& t, const std::string& lc, const std::string& suffixOs)
{
    if (!need(l, t, 1))
    {
        return;
    }

    if (Strings::hasVariables(t[1].text))
    {
        err(l, t[1], T::fmt("%1 must be a literal path", { t[0].text }));
        return;
    }

    bool ok = false;
    const std::string rel = cleanRel(Strings::unescapeLiteral(t[1].text).value_or(t[1].text), &ok);

    if (!ok)
    {
        err(l, t[1], T::fmt("%1 '%2' must be relative to the payload and stay inside it", { t[0].text, t[1].text }));
        return;
    }

    if (!T::has({ "png", "jpg", "jpeg", "bmp" }, T::lower(T::suffix(rel))))
    {
        err(l, t[1], T::fmt("%1 must be a .png, .jpg or .bmp image", { t[0].text }));
        return;
    }

    if (!m_unit.payloadDir.empty())
    {
        // with a payload at hand, the file must be in it
        const std::string root = PayloadDisk::canonical(m_unit.payloadDir);
        const std::string canon =
            rel.starts_with(':') ? std::string() : PayloadDisk::canonical(m_unit.payloadDir + '/' + rel);
        if (root.empty() || !canon.starts_with(root + '/') || !PayloadDisk::isFile(canon))
        {
            err(l, t[1], T::fmt("%1 '%2' is not a file in the payload", { t[0].text, rel }));
            return;
        }
    }

    if (otherOs(suffixOs))
    {
        return;
    }

    (lc == "wizardicon" ? m_prog.wizardIcon : m_prog.wizardImage) = rel;
}

void HeaderReader::bundleId(const Line& l, Words& t, const std::string&, const std::string&)
{
    if (!need(l, t, 1))
    {
        return;
    }

    if (!Patterns::matches("[A-Za-z0-9-]+(\\.[A-Za-z0-9-]+)+", t[1].text))
    {
        err(l, t[1], "MacBundleId must be reverse DNS like \"com.acme.studio\"");
        return;
    }

    m_prog.macBundleId = t[1].text;
}

void HeaderReader::color(const Line& l, Words& t, const std::string&, const std::string& suffixOs)
{
    if (!need(l, t, 1))
    {
        return;
    }

    if (!Patterns::matches("#[0-9A-Fa-f]{6}", t[1].text))
    {
        err(l, t[1], "WizardColor must be a colour like \"#0F766E\"");
        return;
    }

    if (otherOs(suffixOs))
    {
        return;
    }

    m_prog.wizardColor = T::upper(t[1].text);
}

void HeaderReader::langString(const Line& l, Words& t, const std::string&, const std::string&)
{
    if (t.size() < 4 || t.size() % 2 != 0)
    {
        err(l, "expected: LangString NAME lang \"text\" [lang \"text\"]...");
        return;
    }

    const std::string name = T::upper(t[1].text);

    if (m_prog.langStrings.count(name))
    {
        err(l, t[1], T::fmt("LangString '%1' is defined twice", { t[1].text }));
        return;
    }

    std::map<std::string, std::string> per;

    for (std::size_t i = 2; i + 1 < t.size(); i += 2)
    {
        const std::string lang = T::lower(t[i].text);

        if (!Patterns::matches("[a-z]{2,3}(-[A-Za-z0-9]{2,8})?", lang))
        {
            err(l, t[i], T::fmt("'%1' is not a language code (use e.g. en, de, pt-BR)", { t[i].text }));
            return;
        }

        if (per.count(lang))
        {
            err(l, t[i], T::fmt("language '%1' given twice for %2", { lang, t[1].text }));
            return;
        }

        if (Strings::hasVariables(t[i + 1].text))
        {
            err(l, t[i + 1], "LangString texts cannot reference variables");
            return;
        }

        const auto text = Strings::unescapeLiteral(t[i + 1].text);

        if (!text)
        {
            err(l, t[i + 1], "invalid escape in LangString text");
            return;
        }

        per[lang] = *text;
    }

    m_prog.langStrings[name] = per;
}

void HeaderReader::finish(const Line& last)
{
    m_requirements.finish();
    m_pages.finish(last);
    m_prog.installDir = m_ownDir.empty() ? m_anyDir : m_ownDir;
}

void HeaderReader::finishActivation()
{
    m_activation.finish();
}

} // namespace updraft::uds
