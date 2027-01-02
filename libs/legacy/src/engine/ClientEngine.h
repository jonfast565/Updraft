// +--------------------------------------------------------------------------------------------------+
// | File:        ClientEngine.h                                                                      |
// | Description: The engine of all old clients: puts the parts together and says in which order they |
// |              work.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AboutPage.h"
#include "Choices.h"
#include "ChosenSoftware.h"
#include "Common.h"
#include "Fetcher.h"
#include "HelpDesk.h"
#include "Installs.h"
#include "OfferFinder.h"
#include "Orders.h"
#include "OwnChange.h"
#include "OwnComputer.h"
#include "OwnProduct.h"
#include "PolicyCheck.h"
#include "Record.h"
#include "Reports.h"
#include "SoftwareRemoval.h"
#include "StatusWords.h"
#include "SystemCare.h"
#include "updraft/legacy/Engine.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace updraft::legacy
{

// The engine of all old clients: puts the parts together and says in which order they work.
class ClientEngine final : public Engine
{
public:
    ClientEngine(Host& host, Config config, std::string folder);

    bool open(std::string* why) override;

    bool check(std::string* why) override { return m_policyCheck.check(why); }

    bool install(const std::string& product, std::string* why) override { return m_installs.install(product, why); }

    void installAutomatic() override;

    void installAll() override { m_installs.installAll(); }

    bool talk(bool takeCommands = true) override;

    Waiting hear() override;

    bool isCurrent() const override { return m_common.file.isCurrent(); }

    bool hasOrders() const override { return m_common.commands && m_common.commands->waiting(); }

    void obey() override { m_orders.obey(); }

    bool isDue() const override { return m_restarts.isDue(); }

    bool plans() const override { return !m_restarts.words().empty(); }

    const std::string& fleetTrouble() const override { return m_common.fleetTrouble; }

    bool nothingYet() const override { return m_common.nothingYet; }

    bool hasFleet() const override { return m_common.hasFleet(); }

    bool pause(bool paused, std::string* why) override { return m_choices.pause(paused, why); }

    bool paused() const override { return m_common.state.paused; }

    bool skip(const std::string& product, std::string* why) override { return m_choices.skip(product, why); }

    bool offerAgain(const std::string& product, std::string* why) override
    {
        return m_choices.offerAgain(product, why);
    }

    bool later(const std::string& product, const std::string& when, std::string* why) override
    {
        return m_choices.later(product, when, why);
    }

    bool setChannel(const std::string& product, const std::string& channel, std::string* why) override
    {
        return m_choices.setChannel(product, channel, why);
    }

    void takesOver() override { m_common.takesOver = true; }

    bool takeOver(const std::string& product, std::string* why) override { return m_installs.takeOver(product, why); }

    bool replaceBy(const std::string& product, const std::string& version, std::string* why) override
    {
        return m_installs.replaceBy(product, version, why);
    }

    bool rollBack(const std::string& product, std::string* why, bool byItself = false) override
    {
        return m_installs.rollBack(product, why, byItself);
    }

    bool reinstall(const std::string& product, std::string* why) override { return m_installs.reinstall(product, why); }

    std::vector<SoftwareStatus> software() const override { return m_chosenSoftware.software(); }

    void fetchIcons() override { m_chosenSoftware.fetchIcons(); }

    bool get(const std::string& id, std::string* why) override { return m_chosenSoftware.get(id, why); }

    bool remove(const std::string& id, std::string* why) override { return m_chosenSoftware.remove(id, why); }

    bool ask(const std::string& id, const std::string& note, std::string* why) override
    {
        return m_chosenSoftware.ask(id, note, why);
    }

    bool askForHelp(const std::string& subject, const std::string& note, std::string* why) override
    {
        return m_helpDesk.askForHelp(subject, note, why);
    }

    bool asksForHelp() const override { return m_helpDesk.asksForHelp(); }

    bool showsPrograms() const override
    {
        return m_common.config.selfService.programs && m_common.host.listsPrograms();
    }

    bool opensFiles() const override { return m_common.files != nullptr; }

    std::vector<std::string> services() const override;

    std::vector<FleetAdvice::Item> attention() const override { return m_helpDesk.attention(); }

    std::optional<base::TimePoint> advisedAt() const override;

    std::vector<ProductStatus> status() const override { return m_statusWords.status(); }

    std::string machineId() const override { return m_common.machineId(); }

    std::string platform() const override { return m_common.host.platform(); }

    const std::vector<State::Past>& history() const override { return m_common.state.history; }

    std::vector<std::pair<std::string, std::string>> facts() const override;

    std::string clock() const override;

private:
    void joinFleet();
    base::Json editions() const; // of what the fleet publishes, where its own server does
    void openFiles();
    void settle(); // an install that was cut off

    Common m_common;
    Record m_record;
    std::unique_ptr<OwnChange> m_ownChange; // as this system lets it
    OfferFinder m_offerFinder;
    Fetcher m_fetcher;
    Installs m_installs;
    SoftwareRemoval m_softwareRemoval;
    ChosenSoftware m_chosenSoftware;
    Choices m_choices;
    StatusWords m_statusWords;
    OwnComputer m_ownComputer;
    HelpDesk m_helpDesk;
    AboutPage m_aboutPage;
    Reports m_reports;
    OwnProduct m_ownProduct;
    PolicyCheck m_policyCheck;
    SystemCare m_systemCare;
    Restarts m_restarts;
    Orders m_orders;
};

} // namespace updraft::legacy
