// +--------------------------------------------------------------------------------------------------+
// | File:        HeaderReader.h                                                                      |
// | Description: The lines outside of sections and functions: what the package is, how its setup     |
// |              looks, and what it asks for.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ActivationReader.h"
#include "LineReader.h"
#include "PageReader.h"
#include "RequirementReader.h"

#include <cstddef>
#include <map>
#include <string>

namespace updraft::uds
{

// The lines outside of sections and functions: what the package is, how its setup looks, and what it asks for.
class HeaderReader : public LineReader
{
public:
    explicit HeaderReader(ScriptUnit& unit)
        : LineReader(unit),
          m_requirements(unit),
          m_activation(unit),
          m_pages(unit)
    {}

    void read(const Line& l, Words t, const std::string& lc, const std::string& suffixOs);
    void finish(const Line& last); // of the script; the sections are read
    void finishActivation();       // after what the functions may do was checked

private:
    using Handler = void (HeaderReader::*)(const Line&, Words&, const std::string& lc, const std::string& suffixOs);

    static const std::map<std::string, Handler>& handlers();

    bool need(const Line& l, const Words& t, std::size_t n);

    void product(const Line& l, Words& t, const std::string&, const std::string&);

    void name(const Line& l, Words& t, const std::string&, const std::string&)
    {
        if (need(l, t, 1))
        {
            m_prog.name = t[1].text;
        }
    }

    void version(const Line& l, Words& t, const std::string&, const std::string&);

    void installDir(const Line& l, Words& t, const std::string&, const std::string& suffixOs);

    void execLevel(const Line& l, Words& t, const std::string&, const std::string&);

    // WizardIcon|WizardImage "path/in/payload.png": the publisher's art for the setup wizard
    void wizardArt(const Line& l, Words& t, const std::string& lc, const std::string& suffixOs);

    // MacBundleId "com.acme.studio": what `updraftctl macapp` names the setup app (reverse DNS)
    void bundleId(const Line& l, Words& t, const std::string&, const std::string&);

    // WizardColor "#RRGGBB": the accent for buttons, progress and the default art
    void color(const Line& l, Words& t, const std::string&, const std::string& suffixOs);

    void activation(const Line& l, Words& t, const std::string&, const std::string&) { m_activation.read(l, t); }

    void requirement(const Line& l, Words& t, const std::string&, const std::string&) { m_requirements.read(l, t); }

    void pageEnd(const Line& l, Words&, const std::string&, const std::string&) { m_pages.pageEnd(l); }

    void field(const Line& l, Words& t, const std::string&, const std::string&) { m_pages.field(l, t); }

    void page(const Line& l, Words& t, const std::string&, const std::string& suffixOs)
    {
        m_pages.page(l, t, suffixOs);
    }

    void var(const Line&, Words&, const std::string&, const std::string&) {} // declared during prescan

    // LangString NAME lang "text" [lang "text"]...   (the name was declared as a variable by the prescan)
    void langString(const Line& l, Words& t, const std::string&, const std::string&);

    RequirementReader m_requirements;
    ActivationReader m_activation;
    PageReader m_pages;
    std::string m_anyDir; // InstallDir, and that of this system
    std::string m_ownDir;
};

} // namespace updraft::uds
