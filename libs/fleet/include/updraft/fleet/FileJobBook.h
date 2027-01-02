// +--------------------------------------------------------------------------------------------------+
// | File:        FileJobBook.h                                                                       |
// | Description: What a machine keeps of its file-job commands beside the operations themselves, so  |
// |              that a job goes on after a restart: the keys of the parcels, who may read what goes |
// |              back, and until when it is tried.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/files/FileBook.h"
#include "updraft/files/Operation.h"
#include "updraft/files/ParcelOut.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/MachineLetter.h"
#include "updraft/model/SealedLetter.h"

#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace updraft::fleet
{

// What a machine keeps of its file-job commands beside the operations themselves, so that a job goes on after a
// restart: the keys of the parcels, who may read what goes back, and until when it is tried. Every agent's; the locks
// around it are its user's.
class UPDRAFT_FLEET_EXPORT FileJobBook
{
public:
    static constexpr std::chrono::hours kLonger{ 24 * 7 }; // after the command's end, as long as a shelf keeps files

    struct Job
    {
        std::uint64_t number = 0; // in the queue
        std::uint64_t size = 0;   // of the parcel
        std::string key;          // of one that comes
        std::vector<std::string> readers;
        std::string list; // the SHA-256 of what the parcel that goes back has in it
        files::ParcelOut::Lock lock;
        files::ParcelOut::Lock spare; // for the next list, where it can't be made at once
        base::TimePoint until{};
    };

    struct Ended // how a command ended, in the words of its result
    {
        std::string command;
        std::string outcome;
        std::string code; // never the detail: it has names in it
    };

    static files::Operation operation(const Command& c, const std::string& by,
                                      const std::string& within = {}); // for the queue

    void add(const Command& c, std::uint64_t number);
    Job* find(const std::string& command);

    std::map<std::string, Job>& all() { return m_jobs; }

    bool late(const std::string& command, base::TimePoint now) const;       // nobody will bring its files any more
    std::vector<Ended> over(const std::vector<files::FileBook::Row>& rows); // takes them out

    // A key for what goes back, in a letter to whoever may read it.
    static files::ParcelOut::Lock locked(const std::string& command, const std::string& machine, std::string key,
                                         const std::vector<std::string>& readers, const MachineLetter::Sign& sign,
                                         const SealedLetter::Seed& seed);

    base::Json toJson() const;
    void read(const base::Json& json);

private:
    static base::Json json(const Job& job);
    static Job readJob(const base::Json& json);

    std::map<std::string, Job> m_jobs; // by command
};

} // namespace updraft::fleet
