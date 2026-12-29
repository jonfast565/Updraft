#include "updraft/installers/OwnSetup.h"

#include "SetupFile.h"

#include "updraft/plain_setup/SetupPayload.h"

namespace updraft::installers
{

using plain_setup::SetupList;

std::optional<SetupList> OwnSetup::read(const std::string& path)
{
    SetupFile file(path);
    std::string why;
    const auto payload = plain_setup::SetupPayload::find(file, &why);

    return payload ? std::optional(payload->list()) : std::nullopt;
}

std::string OwnSetup::remover(const SetupList& list)
{
    const bool isUsual = list.folder.starts_with(SetupList::kProgramFiles);
    const std::string folder =
        isUsual ? "C:\\Program Files" + list.folder.substr(SetupList::kProgramFiles.size()) : list.folder;

    return folder + "\\" + std::string(SetupList::kRemover);
}

} // namespace updraft::installers
