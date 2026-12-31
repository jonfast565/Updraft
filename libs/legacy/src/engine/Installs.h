// +--------------------------------------------------------------------------------------------------+
// | File:        Installs.h                                                                          |
// | Description: Installs, checks how it went, and goes back.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Common.h"
#include "Fetcher.h"
#include "Offer.h"
#include "OfferFinder.h"
#include "OwnChange.h"
#include "Record.h"
#include "updraft/base/Version.h"
#include "updraft/legacy/Attempt.h"
#include "updraft/legacy/Product.h"
#include "updraft/legacy/RunResult.h"
#include "updraft/model/InstallerSpec.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

// Installs, checks how it went, and goes back.
class Installs
{
public:
    Installs(Common& common, Record& record, OfferFinder& offerFinder, Fetcher& fetcher, OwnChange& ownChange);

    bool install(const std::string& product, std::string* why); // a person asked for it; needs a check
    void installThese(const std::vector<const Product*>& all);
    void installAll(); // a person asked for everything that needs no answers
    bool run(const Product& product, const Offer& offer, std::string* why);
    bool rollBack(const std::string& product, std::string* why,
                  bool byItself = false); // to the version before, and skips the one it leaves
    bool reinstall(const std::string& product, std::string* why);
    std::string runUninstaller(const InstallerSpec& spec, const base::Version& version) const; // "" = it is gone
    bool takeOver(const std::string& product, std::string* why);
    // The same for a client that came by an .msi: this is a copy of the old one, and that version's .msi replaces it.
    bool replaceBy(const std::string& product, const std::string& version, std::string* why);

private:
    bool execute(const Product& product, const Offer& offer, const std::string& file, std::string* why);
    bool setUp(const Product& product, const Offer& offer, const std::string& file,
               std::string* why); // an Updraft package
    std::string signerProblem(const std::string& file, const InstallerSpec::Signer& signer) const;
    RunResult runInstaller(const Product& product, const Offer& offer, const std::string& file); // the vendor's
    Attempt judge(const InstallerSpec& spec, const RunResult& result, bool* restart) const;
    std::string health(const Product& product) const; // "" = healthy, or not asked for
    bool unhealthy(const Product& product, const Offer& offer, const std::string& ill, std::string* why);
    bool goBack(const Product& product, const Offer& older, bool chosen, std::string* why); // chosen: by a person

    Common& m_common;
    Record& m_record;
    OfferFinder& m_offerFinder;
    Fetcher& m_fetcher;
    OwnChange& m_ownChange;
};

} // namespace updraft::legacy
