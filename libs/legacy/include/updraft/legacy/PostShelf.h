// +--------------------------------------------------------------------------------------------------+
// | File:        PostShelf.h                                                                         |
// | Description: The fleet server's shelf for the files of one command, over the sealed requests of  |
// |              an old client.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/files/Shelf.h"
#include "updraft/legacy/Export.h"

#include <functional>
#include <string>

namespace updraft::legacy
{

// The fleet server's shelf for the files of one command, over the sealed requests of an old client. Each waits for its
// answer, so it is there at once.
class UPDRAFT_LEGACY_EXPORT PostShelf : public files::Shelf
{
public:
    // Membership::files: `what` comes after the command's number in the address.
    using Post =
        std::function<std::string(const std::string& what, const base::Json& body, int* status, base::Json* answer)>;

    PostShelf(Post post, std::string command)
        : m_post(std::move(post)),
          m_command(std::move(command))
    {}

    void get(std::uint64_t chunk, std::size_t count, Done done) override;
    void begin(std::uint64_t size, const std::string& letter, Done done) override;
    void put(std::uint64_t chunk, std::string bytes, Done done) override;

private:
    Answer ask(const std::string& what, const base::Json& body) const;

    Post m_post;
    std::string m_command;
};

} // namespace updraft::legacy
