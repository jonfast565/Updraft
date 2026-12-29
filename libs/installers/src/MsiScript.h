// +--------------------------------------------------------------------------------------------------+
// | File:        MsiScript.h                                                                         |
// | Description: The description of an .msi that wixl reads: folders, a component for each file, the |
// |              place in the menu, and what Windows does with other versions.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MsiTexts.h"

#include "updraft/base/XmlElement.h"
#include "updraft/installers/Layout.h"

#include <map>
#include <string>

namespace updraft::installers
{

// The description of an .msi that wixl reads: folders, a component for each file, the place in the menu, and what
// Windows does with other versions.
class MsiScript
{
public:
    MsiScript(const Layout& layout, MsiTexts* texts)
        : m_layout(layout),
          m_texts(*texts)
    {}

    // `sources` has the file number n as "f<n>"; `icon` is "" or an .ico. "" in *why, or what is wrong.
    std::string write(const std::string& sources, const std::string& icon, std::string* why);

private:
    void start(const std::string& icon);
    void addPlace(); // the folder it is installed to
    void addFolder(const std::string& path);
    void addEmptyFolder(const std::string& path);
    void addFile(const PackedFile& file, const std::string& source);
    void addOffer(base::XmlElement* component, const std::string& file);
    base::XmlElement& component(const std::string& path); // a new one, in the folder that holds `path`
    std::string idFor(const std::string& what) const;     // the same for every version of the product
    static std::string parentOf(const std::string& path);

    const Layout& m_layout;
    MsiTexts& m_texts;
    base::XmlElement m_root;
    base::XmlElement m_product;
    base::XmlElement m_feature;
    std::map<std::string, std::string> m_folders; // ids, by path
    int m_components = 0;
};

} // namespace updraft::installers
