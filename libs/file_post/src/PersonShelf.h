// +--------------------------------------------------------------------------------------------------+
// | File:        PersonShelf.h                                                                       |
// | Description: The shelf as a person who is signed in uses it: one parcel they leave, or one that  |
// |              a machine left for a command.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/file_post/FilePost.h"
#include "updraft/files/Shelf.h"
#include "updraft/io/HttpClient.h"

#include <string>

namespace updraft::file_post
{

// The shelf as a person who is signed in uses it: one parcel they leave, or one that a machine left for a command.
class PersonShelf : public files::Shelf
{
public:
    PersonShelf(io::HttpClient& http, const FilePost::Place& place, std::string path)
        : m_http(http),
          m_place(place),
          m_path(std::move(path))
    {}

    static std::string leaving(const std::string& parcel) { return "/" + parcel; }

    static std::string taking(const std::string& command, const std::string& machine)
    {
        return "/" + command + "/" + machine;
    }

    void get(std::uint64_t chunk, std::size_t count, Done done) override;
    void begin(std::uint64_t size, const std::string& letter, Done done) override;
    void put(std::uint64_t chunk, std::string bytes, Done done) override;
    void drop(Done done);

    bool full() const { return m_full; } // it takes nothing more

    const std::string& said() const { return m_said; } // why it last refused, in the server's words

private:
    void send(const std::string& method, const std::string& path, std::string body, bool wantsBytes, Done done);
    static constexpr int kFull = 507;

    static Answer read(int status, std::string bytes, bool wantsBytes);

    io::HttpClient& m_http;
    FilePost::Place m_place;
    std::string m_path; // below /admin/files
    bool m_full = false;
    std::string m_said;
};

} // namespace updraft::file_post
