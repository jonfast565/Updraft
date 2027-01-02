#include "updraft/files/CodeWords.h"

#include <map>

namespace updraft::files
{

std::string CodeWords::of(const std::string& code)
{
    static const std::map<std::string, std::string> words
    {
        {
            "files-off",
            "The machine's owner has not allowed it (files.enabled in its agent's settings)."
        },
        {
            "files-change-off",
            "The machine's owner allows looking and getting only (files.change in its agent's settings)."
        },
        {
            "build-folder-off",
            "The machine's owner has named no folder for files that no person approved (automation.build_folder in its agent's settings)."
        },
        {
            "build-folder",
            "Without a person files can only be sent into the machine's build folder and got out of it."
        },
        {
            "cosign",
            "The machine's owner wants two people to approve some commands, so one person may only look and get."
        },
        {
            "gone",
            "It is no longer there."
        },
        {
            "exists",
            "There is one with that name already."
        },
        {
            "permission",
            "The system doesn't let the agent do that."
        },
        {
            "link",
            "The way there leads over a link, and links are not followed."
        },
        {
            "special",
            "It is a device or something like it, not a file."
        },
        {
            "volume",
            "That isn't done across two disks, or to a whole disk."
        },
        {
            "full",
            "There is no room for it."
        },
        {
            "not-empty",
            "The folder is not empty."
        },
        {
            "not-folder",
            "It is not a folder."
        },
        {
            "failed",
            "The system refused it."
        },
        {
            "in-use",
            "Something on the machine is using it."
        },
        {
            "name",
            "The machine's system doesn't allow that name."
        },
        {
            "own",
            "It belongs to Updraft itself."
        },
        {
            "not-listed",
            "The machine's owner allows only certain folders."
        },
        {
            "system-folder",
            "The system needs this folder."
        },
        {
            "path",
            "That is not a path on this machine."
        },
        {
            "into-itself",
            "A folder can't go into itself."
        },
        {
            "same",
            "It is there already."
        },
        {
            "size",
            "It is larger than the machine's owner allows."
        },
        {
            "disk",
            "The disk could not be read or written."
        },
        {
            "hash",
            "It did not arrive as it was sent."
        },
        {
            "protocol",
            "The two sides did not understand each other."
        },
        {
            "too-many",
            "Those are too many at once."
        },
        {
            "links-left",
            "Links in it were left out."
        },
        {
            "away",
            "Nobody came back for it."
        },
        {
            "unknown",
            "This computer no longer knows about it."
        },
        {
            "removed",
            "It was removed."
        },
        {
            "over",
            "It is over already."
        },
        {
            "more",
            "There is more than is shown."
        },
        {
            "file-job",
            "The machine does not understand what it was asked to do."
        },
        {
            "no-place",
            "The machine's system has no such place."
        },
        {
            "not-kept",
            "The fleet server no longer has the files."
        },
        {
            "refused",
            "The fleet server does not take the files."
        },
        {
            "sealed-key",
            "The machine can't open it."
        },
        {
            "busy",
            "The machine has too many operations already."
        },
        {
            "cancelled",
            "It was stopped."
        },
        {
            "expired",
            "Nobody took it in time."
        }
    };

    const auto known = words.find(code);

    return known == words.end() ? std::string() : known->second;
}

} // namespace updraft::files
