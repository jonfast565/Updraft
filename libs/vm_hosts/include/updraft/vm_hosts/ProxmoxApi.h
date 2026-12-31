// +--------------------------------------------------------------------------------------------------+
// | File:        ProxmoxApi.h                                                                        |
// | Description: Calls Proxmox VE's REST API, sending the token only to the owner's address.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Proxmox VE's REST API, asked one call at a time: a call returns once it is answered, so it belongs on a worker
// thread. The API token goes to the owner's address only (no redirect is followed, no proxy used) and never into a
// message. Messages reach the fleet server, so they hold neither the address nor a node's name.

#include "updraft/base/Json.h"
#include "updraft/vm_hosts/Export.h"
#include "updraft/vm_hosts/VmSettings.h"

#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::vm_hosts
{

class UPDRAFT_VM_HOSTS_EXPORT ProxmoxApi
{
public:
    using Form = std::vector<std::pair<std::string, std::string>>;

    struct Answer
    {
        int status = 0; // 0 = no answer came
                        // error: why none came
        std::string body;
        std::string error;
    };

    // `path` starts after /api2/json and is encoded already; `form` is the body of a POST or PUT and the query of the
    // others.
    using Send = std::function<Answer(const std::string& method, const std::string& path, const Form& form)>;

    struct Reply
    {
        int status = 0;
        base::Json data;
        std::string error; // "" = done

        bool ok() const { return error.empty(); }
    };

    explicit ProxmoxApi(Send send)
        : m_send(std::move(send))
    {}

    Reply get(const std::string& path, const Form& query = {}) const { return call("GET", path, query); }

    Reply post(const std::string& path, const Form& form = {}) const { return call("POST", path, form); }

    Reply put(const std::string& path, const Form& form = {}) const { return call("PUT", path, form); }

    Reply remove(const std::string& path, const Form& query = {}) const { return call("DELETE", path, query); }

    static Send overHttps(const VmSettings::Proxmox& server);
    static Reply read(const std::string& what, const Answer& a);
    static std::string withoutWord(const std::string& text,
                                   const std::string& word); // "the node" for each whole word of it
    static std::string encode(const Form& form);
    static bool validToken(std::string_view token); // user@realm!name=secret
    static bool validId(std::string_view id);       // a node's, storage's or pool's name
    static constexpr std::size_t kMaxAnswer = 8 * 1024 * 1024;

private:
    static bool wordOf(std::string_view s, std::size_t max, std::string_view also);
    static std::string saidBy(const base::Json& answer);
    static bool inWord(char c);
    static std::string subject(const std::string& path);

    Reply call(const std::string& method, const std::string& path, const Form& form) const;
    Send m_send;
};

} // namespace updraft::vm_hosts
