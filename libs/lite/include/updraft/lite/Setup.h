#pragma once
#include "updraft/lite/Export.h"
#include "updraft/lite/Host.h"

#include <memory>
#include <string>

namespace updraft::lite {

// Installs Updraft packages (.upkg). All of it or nothing: an install that fails, or that the computer did not live to finish,
// is put back as it was.
class UPDRAFT_LITE_EXPORT Setup {
public:
    Setup(Host &host, std::string folder);        // the client's own folder
    ~Setup();

    struct Order {
        std::string product, version;
        std::string previous;                     // what is installed now, "" = nothing
        std::string mode;                         // install | upgrade | downgrade | repair
        std::string applications = {};            // the owner's folder for them, "" = the system's
        int seconds = 3600;
        std::string into = {};                    // the folder it goes into, whatever its script says
        std::int64_t size = 0;                    // of the package, 0 = not said
        bool rehearsal = false;                   // only to see that it works there: nothing is remembered as installed
    };
    // "" or why not; then nothing is changed. `file`: the verified package. Until keep() it can still be put back.
    std::string install(const std::string &file, const Order &order, bool *restart);
    std::string keep();
    std::string putBack();

    // After a start: true when an install was cut off. *trouble says what could not be put back.
    bool recover(std::string *trouble);

private:
    struct Parts;
    std::string carryOut(const std::string &file, const Order &order, bool *restart);
    std::unique_ptr<Parts> d;
};

} // namespace updraft::lite
