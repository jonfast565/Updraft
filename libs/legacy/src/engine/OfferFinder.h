// +--------------------------------------------------------------------------------------------------+
// | File:        OfferFinder.h                                                                       |
// | Description: What the policy comes to on this computer: which version of a product may be        |
// |              installed, and why not.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Common.h"
#include "Offer.h"
#include "OwnChange.h"
#include "updraft/base/Result.h"
#include "updraft/base/Version.h"
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Product.h"
#include "updraft/legacy/ProductState.h"
#include "updraft/model/Artifact.h"
#include "updraft/model/InstallerSpec.h"
#include "updraft/model/InstallGate.h"
#include "updraft/model/InstallPermit.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/Policy.h"
#include "updraft/model/Resolution.h"
#include "updraft/model/ResolveContext.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

// What the policy comes to on this computer: which version of a product may be installed, and why not.
class OfferFinder
{
public:
    // What a version is looked at for. Back: a person or a failed health check wants the one before, and an Updraft
    // package needs no grant for that, as on the agent; a vendor's installer does. Leaving: whatever became of its
    // grant, it may go.
    enum class For
    {
        Install,
        Back,
        Leaving
    };

    OfferFinder(Common& common, OwnChange& ownChange);

    Offer offerFor(const Policy& policy, const Product& product) const;
    Offer exactly(const Product& product, const base::Version& version,
                  For what = For::Install) const; // this very version, whatever the policy offers
    Resolution resolved(const Policy& policy, const ResolveContext& ctx) const;
    std::vector<std::string> ownGroups() const; // host groups of this computer's own file
    static std::string fileName(const Artifact& artifact);
    std::string vendorAddress(const Artifact& artifact, Address* from) const;
    InstallGate::Result gate(const Product& product, const Offer& offer) const; // when it may install by itself
    bool due(const Product& product) const;
    void noteOffers(); // since when each is on offer
    std::string uninstallRefusal(const Product& product, const Offer& current, const Offer& older) const;
    std::string
    uninstallerRefusal(const InstallerSpec& spec) const; // "" = this system can run it, and tell how it ended
    std::string undoRefusal(const Product& product,
                            const ProductState& p) const; // for a person: "" = they may go back from it
    std::string grantRefusal(const Artifact& artifact, const Product& product, bool* settings,
                             For what = For::Install) const;
    InstallPermit::Facts permitFacts(const Artifact& artifact, const Product& product, For what = For::Install) const;
    bool known(const std::string& product, std::string* why) const; // it is in the settings, and was checked

private:
    bool isNotForHere(const Product& product, const base::Version& version) const; // nothing in it for this system
    Offer offerOf(const Policy& policy, const Product& product, const ResolveContext& ctx,
                  const Resolution& resolution) const;                        // the newer version that this comes to
    Offer backTo(const Product& product, const base::Version& version) const; // the publisher wants an older one
    base::Result<Manifest> manifest(const Product& product,
                                    const base::Version& version) const; // when its signature counts here
    ResolveContext contextOf(const Product& product) const;
    std::string platformOf(const Product& product) const;
    std::string refusal(const Manifest& manifest, const Product& product, bool* settings,
                        For what = For::Install) const;

    Common& m_common;
    OwnChange& m_ownChange;
};

} // namespace updraft::legacy
