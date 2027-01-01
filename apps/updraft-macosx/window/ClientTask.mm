#include "ClientTask.h"

#include <cstdio>
#include <cstdlib>
#include <unistd.h>

namespace updraft::macosx
{

namespace
{

// The words arrive as arguments and are quoted by AppleScript itself, so nothing in them is read as a command.
NSString* const kAsk = @"on run argv\n"
                        "set line to \"\"\n"
                        "repeat with word_ in argv\n"
                        "set line to line & quoted form of word_ & \" \"\n"
                        "end repeat\n"
                        "do shell script line & \">/dev/null 2>&1; echo $?\" with administrator privileges\n"
                        "end run";

NSString* path(const std::string& s)
{
    return [NSString stringWithUTF8String:s.c_str()];
}

} // namespace

bool ClientTask::start(const std::vector<std::string>& arguments)
{
    const std::string program = m_folder + "/updraft-client";

    m_asked = access(m_folder.c_str(), W_OK) != 0;

    NSMutableArray* words = [NSMutableArray array];

    if (m_asked)
    {
        [words addObjectsFromArray:[NSArray arrayWithObjects:@"-e", kAsk, path(program), nil]];
    }

    for (const std::string& a : arguments)
    {
        [words addObject:path(a)];
    }

    if (access(program.c_str(), X_OK) != 0)
    {
        return false;
    }

    [m_task release];
    m_task = [[NSTask alloc] init];
    [m_task setLaunchPath:m_asked ? @"/usr/bin/osascript" : path(program)];
    [m_task setArguments:words];
    [m_task setStandardInput:[NSFileHandle fileHandleWithNullDevice]];
    [m_task setStandardOutput:m_asked ? (id)[NSPipe pipe] : (id)[NSFileHandle fileHandleWithNullDevice]];
    [m_task setStandardError:[NSPipe pipe]];
    [m_task launch];
    return true;
}

std::string ClientTask::text(NSPipe* pipe)
{
    NSData* data = [[pipe fileHandleForReading] readDataToEndOfFile];

    return std::string(static_cast<const char*>([data bytes]), [data length]);
}

ClientTask::End ClientTask::finish(std::string* error)
{
    constexpr int kBusy = 3;
    const std::string said = text([m_task standardError]);
    int code = [m_task terminationStatus];

    if (m_asked && code != 0)
    {
        *error = said;

        return said.find("-128") != std::string::npos ? End::Cancelled : End::Failed; // -128: "User canceled"
    }

    if (m_asked)
    {
        code = std::atoi(text([m_task standardOutput]).c_str());
    }

    m_code = code;
    return code == kBusy ? End::Busy : End::Done;
}

bool ClientTask::append(const char* name, const std::string& text) const
{
    std::FILE* file = std::fopen((m_folder + "/" + name).c_str(), "ab");
    const bool written = file && std::fwrite(text.data(), 1, text.size(), file) == text.size();

    return file && std::fclose(file) == 0 && written;
}

std::string ClientTask::file(const char* name) const
{
    NSData* data = [NSData dataWithContentsOfFile:path(m_folder + "/" + name)];

    return data ? std::string(static_cast<const char*>([data bytes]), [data length]) : std::string();
}

} // namespace updraft::macosx
