#include "MsiScript.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/base/Xml.h"

#include <set>
#include <vector>

namespace updraft::installers
{

using base::Text;
using base::XmlElement;

namespace
{

constexpr const char* kTop = "INSTALLDIR";
constexpr const char* kProgramFiles = "C:\\Program Files\\";

}

std::string MsiScript::write(const std::string& sources, const std::string& icon, std::string* why)
{
    std::vector<PackedFile> files = m_layout.files;

    PackedFile::sort(&files);

    std::set<std::string> holding; // the folders with something in them

    for (const PackedFile& file : files)
    {
        holding.insert(parentOf(file.path));
    }

    start(icon);
    addPlace();

    for (std::size_t i = 0; i < files.size(); ++i)
    {
        const PackedFile& file = files[i];

        if (file.in(PackedFile::Kind::File))
        {
            addFolder(parentOf(file.path));
            addFile(file, sources + "/f" + std::to_string(i));
            continue;
        }

        addFolder(file.path);

        if (!holding.contains(file.path))
        {
            addEmptyFolder(file.path);
        }
    }

    m_product.children.push_back(m_feature);
    m_root.name = "Wix";
    m_root.set("xmlns", "http://schemas.microsoft.com/wix/2006/wi");
    m_root.children.push_back(m_product);
    return base::Xml::write(m_root, why);
}

void MsiScript::start(const std::string& icon)
{
    m_product.name = "Product";
    m_product.set("Id", "*").set("UpgradeCode", idFor("product")).set("Language", "1033");
    m_product.set("Name", m_texts.holder(m_layout.name)).set("Manufacturer", m_texts.holder(m_layout.publisher));
    m_product.set("Version", m_layout.version);

    m_product.add("Package")
        .set("InstallerVersion", "500")
        .set("Compressed", "yes")
        .set("InstallScope", "perMachine")
        .set("Comments", "Installer");
    m_product.add("MajorUpgrade")
        .set("AllowSameVersionUpgrades", "yes")
        .set("DowngradeErrorMessage", "A newer version of [ProductName] is installed already.");
    m_product.add("Media").set("Id", "1").set("Cabinet", "files.cab").set("EmbedCab", "yes");
    m_product.add("Property").set("Id", "ARPNOMODIFY").set("Value", "1");

    // Write every file. Otherwise Windows keeps a program that is there with a higher version, or the same, and then
    // removes it with the product's old version.
    m_product.add("Property").set("Id", "REINSTALLMODE").set("Value", "amus");

    if (!icon.empty())
    {
        m_product.add("Icon").set("Id", "app.ico").set("SourceFile", icon);
        m_product.add("Property").set("Id", "ARPPRODUCTICON").set("Value", "app.ico");
    }

    m_feature.name = "Feature";
    m_feature.set("Id", "all").set("Level", "1");
}

void MsiScript::addPlace()
{
    XmlElement& top = m_product.add("Directory").set("Id", "TARGETDIR").set("Name", "SourceDir");

    top.add("Directory").set("Id", "ProgramMenuFolder");
    m_folders[""] = kTop;

    if (!Text::lower(m_layout.folder).starts_with(Text::lower(kProgramFiles)))
    {
        // Windows Installer takes a folder's place from the property of that name
        m_product.add("Property").set("Id", kTop).set("Value", m_texts.holder(m_layout.folder + "\\"));
        m_product.children[m_product.children.size() - 2]
            .add("Directory")
            .set("Id", kTop)
            .set("Name", m_texts.named("Files"));
        return;
    }

    const std::string rest = Text::replaceAll(m_layout.folder.substr(std::string(kProgramFiles).size()), "/", "\\");
    const std::vector<std::string> parts = Text::split(rest, '\\');
    XmlElement* at = &top.add("Directory").set("Id", "ProgramFiles64Folder");
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        const bool isLast = i + 1 == parts.size();

        at = &at->add("Directory")
                  .set("Id", isLast ? kTop : "above" + std::to_string(i))
                  .set("Name", m_texts.named(parts[i]));
    }
}

void MsiScript::addFolder(const std::string& path)
{
    if (m_folders.contains(path))
    {
        return;
    }

    addFolder(parentOf(path));

    const std::string id = "d" + std::to_string(m_folders.size());
    const auto slash = path.rfind('/');

    m_product.add("DirectoryRef")
        .set("Id", m_folders[parentOf(path)])
        .add("Directory")
        .set("Id", id)
        .set("Name", m_texts.named(slash == std::string::npos ? path : path.substr(slash + 1)));
    m_folders[path] = id;
}

XmlElement& MsiScript::component(const std::string& path)
{
    const std::string id = "c" + std::to_string(m_components++);

    m_feature.add("ComponentRef").set("Id", id);
    return m_product.add("DirectoryRef")
        .set("Id", m_folders[parentOf(path)])
        .add("Component")
        .set("Id", id)
        .set("Guid", idFor("file\n" + m_layout.folder + "/" + path))
        .set("Win64", "yes");
}

void MsiScript::addEmptyFolder(const std::string& path)
{
    component(path + "/.").add("CreateFolder");
}

void MsiScript::addFile(const PackedFile& file, const std::string& source)
{
    const std::string id = source.substr(source.rfind('/') + 1);
    XmlElement& in = component(file.path);

    in.add("File")
        .set("Id", id)
        .set("Name", m_texts.named(file.path.substr(file.path.rfind('/') + 1)))
        .set("Source", source)
        .set("KeyPath", "yes");

    if (file.path == m_layout.starts)
    {
        addOffer(&in, id);
    }
}

void MsiScript::addOffer(XmlElement* component, const std::string& file)
{
    if (m_layout.offer == Layout::Offer::Menu)
    {
        // With a target of its own; wixl makes one that repairs the product otherwise
        component->add("Shortcut")
            .set("Id", "menu")
            .set("Directory", "ProgramMenuFolder")
            .set("Name", m_texts.named(m_layout.name))
            .set("Target", "[#" + file + "]")
            .set("WorkingDirectory", kTop);
    }

    if (m_layout.offer != Layout::Offer::Terminal)
    {
        return;
    }

    component->add("Environment")
        .set("Id", "path")
        .set("Name", "PATH")
        .set("Value", "[" + m_folders[parentOf(m_layout.starts)] + "]")
        .set("Part", "last")
        .set("Action", "set")
        .set("System", "yes")
        .set("Permanent", "no");
}

std::string MsiScript::parentOf(const std::string& path)
{
    const auto slash = path.rfind('/');

    return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

std::string MsiScript::idFor(const std::string& what) const
{
    base::Sha256 hash;

    hash.add("updraft msi\n" + m_layout.id + "\n" + Text::lower(what));

    std::string hex = Text::upperUnicode(base::Crypto::toHex(hash.finish()).substr(0, 32));
    hex[12] = '8'; // a GUID of the kind whose maker says how it is made
    hex[16] = 'A';

    return "{" + hex.substr(0, 8) + "-" + hex.substr(8, 4) + "-" + hex.substr(12, 4) + "-" + hex.substr(16, 4) + "-" +
           hex.substr(20) + "}";
}

} // namespace updraft::installers
