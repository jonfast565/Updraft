#pragma once
#include "updraft/mail/Export.h"
#include "updraft/mail/Message.h"

#include <chrono>
#include <functional>
#include <string>

namespace updraft::mail
{

// Gives a mail to a mail server. The connection is encrypted and the server's certificate checked; without TLS only on this computer, and a
// server that does not offer STARTTLS when it is asked for gets neither the password nor the mail.
class UPDRAFT_MAIL_EXPORT Smtp
{
public:
    enum class Security
    {
        StartTls,
        Tls,
        None
    };

    struct Server
    {
        std::string host;
        int port = 587;
        Security security = Security::StartTls;
        std::string user, password;                 // "" = without signing in
        std::string caFile;                         // tests: instead of the system's certificates
        std::chrono::milliseconds timeout{ 60000 }; // for all of it
    };

    static bool available();                     // whether this libcurl knows SMTP
    static std::string problem(const Server& s); // "" = it can be asked
    // Blocks: call it on a thread of its own. `cancelled` ends it early. "" = the server took the mail, else why not, without the password.
    static std::string send(const Server& s, const Message& m, const std::function<bool()>& cancelled = {});
};

} // namespace updraft::mail
