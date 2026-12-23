#pragma once
#include "updraft/lite/StuffIt.h"

#include <string>

namespace updraft::macosx {

// Writes what is in a StuffIt archive into a new folder, with resource forks, types and dates.
class SitWriter : public lite::StuffIt::Sink {
public:
    explicit SitWriter(std::string folder) : m_folder(std::move(folder)) {}
    std::string begin(const lite::StuffIt::Entry &entry) override;
    std::unique_ptr<lite::Stream> fork(const lite::StuffIt::Entry &entry, lite::StuffIt::Fork which) override;
    std::string end(const lite::StuffIt::Entry &entry) override;

private:
    std::string pathOf(const lite::StuffIt::Entry &entry) const;
    static bool describe(const std::string &path, const lite::StuffIt::Entry &entry);
    static bool isProgram(const std::string &path);
    std::string m_folder;
};

} // namespace updraft::macosx
