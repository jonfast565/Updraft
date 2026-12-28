// +--------------------------------------------------------------------------------------------------+
// | File:        Setup.h                                                                             |
// | Description: Installs Updraft packages (.upkg).                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::legacy
{

// Installs Updraft packages (.upkg). All of it or nothing: an install that fails, or that the computer did not live to
// finish, is put back as it was.
class UPDRAFT_LEGACY_EXPORT Setup
{
public:
    Setup(Host& host, std::string folder); // the client's own folder
    ~Setup();

    struct Order
    {
        std::string product;
        std::string version;
        std::string previous;          // what is installed now, "" = nothing
        std::string mode;              // install | upgrade | downgrade | repair | uninstall
        std::string applications = {}; // the owner's folder for them, "" = the system's
        int seconds = 3600;
        std::string into = {};                  // the folder it goes into, whatever its script says
        std::int64_t size = 0;                  // of the package, 0 = not said
        bool rehearsal = false;                 // only to see that it works there: nothing is remembered as installed
        std::vector<std::string> sections = {}; // the optional ones to install, too, by their ids
    };

    // "" or why not; then nothing is changed. `file`: the verified package. Until keep() it can still be put back.
    std::string install(const std::string& file, const Order& order, bool* restart);
    // Takes away what an install left here, all of it or nothing: "" or why not. Until keep() it can still be put back.
    std::string remove(const Order& order, bool* restart);
    // The same for several products together. One that left no record is passed over, unless none did.
    std::string removeAll(const std::vector<Order>& orders, bool* restart);
    // The optional sections that its last install had.
    std::vector<std::string> sections(const std::string& product) const;
    bool has(const std::string& product) const; // something is installed, and it is known how it goes away
    std::string keep();
    std::string putBack();

    // After a start: true when an install was cut off. *trouble says what could not be put back.
    bool recover(std::string* trouble);

private:
    struct Parts;
    std::string carryOut(const std::string& file, const Order& order, bool* restart);
    std::string takeAway(const Order& order, bool* restart);
    std::unique_ptr<Parts> d;
};

} // namespace updraft::legacy
