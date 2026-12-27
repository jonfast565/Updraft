// +--------------------------------------------------------------------------------------------------+
// | File:        SignInMethod.h                                                                      |
// | Description: One way to prove who you are.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <chrono>
#include <functional>
#include <string>

namespace updraft::accounts
{

// One way to prove who you are. The server has two: a password (PasswordSignIn) and a company's provider (SsoSignIn). A
// method only says which account it is; the second factor, the session and the record are the same for all of them.
// A passkey would be a third.
class SignInMethod
{
public:
    struct Attempt
    {
        base::Json body; // the request, as sent
                         // http::Peer
        std::string network;
        std::string address;
        std::string site = {}; // http::Peer::site
    };
    enum class Outcome
    {
        Ok,
        Refused,
        BadRequest,
        TooMany,
        Busy,
        Unavailable
    };

    struct Result
    {
        Outcome outcome = Outcome::Refused;
        std::string message; // for the person; never says whether an account exists
        std::string account; // its id, when Ok
                             // for the record
        std::string subject;
        std::string detail;
        std::chrono::seconds wait{ 0 }; // TooMany
        std::string device;             // the hash of a known device, else ""
        bool ownSecondFactor = false;   // the method answers for the second factor itself (the company's provider)
        bool confirmed = false;         // a code of ours was shown just now
                                        // what the provider said about how, and its refresh token
        std::string amr;
        std::string refresh;
    };

    using Done = std::function<void(Result)>;
    // Runs `f` while nothing else uses the database.
    using Exclusive = std::function<void(const std::function<void()>& f)>;

    virtual ~SignInMethod() = default;
    virtual const char* name() const = 0;
    // Called inside Exclusive; `done` too, now or later on another thread.
    virtual void verify(Attempt attempt, Done done) = 0;
};

} // namespace updraft::accounts
