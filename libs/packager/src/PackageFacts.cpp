#include "updraft/packager/PackageFacts.h"

#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Text.h"
#include "updraft/base/Xml.h"
#include "updraft/base/XmlElement.h"
#include "updraft/mac_apps/Tool.h"

namespace updraft::packager
{

using base::Fs;
using base::XmlElement;

std::string PackageFacts::attribute(const XmlElement& e, const char* name)
{
    const std::string* attribute = e.attribute(name);

    return attribute ? base::Text::trimmedUnicode(*attribute) : std::string();
}

PackageFacts PackageFacts::read(const std::string& pkg)
{
#ifdef __APPLE__
    const base::ScratchDir into;

    const std::string file = Fs::absolutePath(pkg);
    for (const char* part : { "Distribution", "PackageInfo" })
    {
        mac_apps::Tool::ask("/usr/bin/xar", { "-x", "-f", file, "-C", into.path(), part });
    }

    const auto text = [&into](const char* part)
    {
        return Fs::readFile(into.path() + "/" + part, 1 << 20).value_or("");
    };

    return parse(text("Distribution"), text("PackageInfo"));
#else
    (void)pkg;
    return {};
#endif
}

PackageFacts PackageFacts::parse(std::string_view distribution, std::string_view packageInfo)
{
    PackageFacts facts;
    XmlElement root;
    std::string why;

    if (!packageInfo.empty() && base::Xml::read(packageInfo, &root, &why) && root.name == "pkg-info")
    {
        facts.version = attribute(root, "version");
    }

    root = {};

    if (distribution.empty() || !base::Xml::read(distribution, &root, &why))
    {
        return facts;
    }

    std::string ofPart;

    for (const XmlElement& e : root.children)
    {
        if (e.name == "title")
        {
            facts.name = base::Text::trimmedUnicode(e.text);
        }

        if (e.name == "product" && facts.version.empty())
        {
            facts.version = attribute(e, "version");
        }

        if (e.name == "pkg-ref" && ofPart.empty())
        {
            ofPart = attribute(e, "version");
        }
    }

    if (facts.version.empty() && ofPart != "0")
    {
        facts.version = ofPart;
    }

    return facts;
}

} // namespace updraft::packager
