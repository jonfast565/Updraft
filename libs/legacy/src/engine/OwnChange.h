// +--------------------------------------------------------------------------------------------------+
// | File:        OwnChange.h                                                                         |
// | Description: How this client gets a newer version of itself: one class for each way              |
// |              (Host::ownWay).                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Common.h"
#include "Offer.h"
#include "Record.h"
#include "updraft/base/Version.h"
#include "updraft/legacy/Product.h"
#include "updraft/model/Artifact.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::legacy
{

// How this client gets a newer version of itself: one class for each way (Host::ownWay). What only some of them do has
// a default here, for those that don't.
class OwnChange
{
public:
    OwnChange(Common& common, Record& record);
    virtual ~OwnChange() = default;
    OwnChange(const OwnChange&) = delete;
    OwnChange& operator=(const OwnChange&) = delete;

    static std::unique_ptr<OwnChange> of(Common& common, Record& record); // as this computer's client does it

    virtual bool inPlace() const { return false; } // it is installed like any other package, while this one runs

    virtual bool byCopy() const { return false; } // a copy of this client does it: replace()

    bool possible() const; // this client can be replaced at all

    virtual std::string platform() const; // of the package that replaces this client

    // Why this one can't be used, "" = it can. Windows Installer would undo what an Updraft package changed in its
    // files.
    std::string refusal(const Artifact& artifact) const;

    // Starts the program that does the rest once this one has ended.
    virtual bool handOver(const Product& product, const Offer& offer, const std::string& file, std::string* why);

    // The copy's part. `failed`: why there is no file. "" or why it did not work.
    virtual std::string replace(const Product& product, const Offer& offer, const std::string& file, std::string failed,
                                bool* restart);

    std::string proof(const std::string& folder,
                      const base::Version& version) const; // "" = the client there runs, and is that version

protected:
    static constexpr const char* kChanged = "The file changed on this computer before it could be opened";

    virtual std::string kindRefusal(bool msi) const; // for a package of that kind

    std::string next() const; // the folder of the one that does the rest
    bool startNext(const Product& product, const Offer& offer, const std::vector<std::string>& args, std::string* why);

    Common& m_common;
    Record& m_record;
};

} // namespace updraft::legacy
