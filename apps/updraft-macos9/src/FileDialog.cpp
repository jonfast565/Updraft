#include "FileDialog.h"

#include "Hfs.h"
#include "MacFile.h"

#include <StandardFile.h>

namespace updraft::macos9
{

bool FileDialog::pick(OSType type, std::string* path)
{
    SFReply reply = {};
    SFTypeList types = { type, 0, 0, 0 };

    const Point at =
    {
        80,
        90
    };

    SFGetFile(at, "\p", nullptr, type ? 1 : -1, types, nullptr, &reply);

    FSSpec file;

    if (!reply.good || Hfs::spec(reply.vRefNum, 0, reply.fName, &file) != noErr)
    {
        return false;
    }

    *path = MacFile::pathOf(file);

    return !path->empty();
}

} // namespace updraft::macos9
