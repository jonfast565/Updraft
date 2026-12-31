// +--------------------------------------------------------------------------------------------------+
// | File:        FleetVerb.h                                                                         |
// | Description: One verb of updraftctl fleet that asks a fleet server.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Admin.h"
#include "fleet/FleetApi.h"
#include "SecondApproval.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <optional>
#include <string>

// One verb of updraftctl fleet that asks a fleet server. A new one is a class of its own and a line in
// FleetCommand::verbs().
class FleetVerb
{
public:
    static constexpr int kOk = 0;
    static constexpr int kFail = 1;
    static constexpr int kUsage = 2;

    explicit FleetVerb(const updraft::base::CommandLine& p)
        : m_p(p),
          m_admin(p.value("server"), FleetApi::tokenFor(p.value("server")))
    {}

    FleetVerb(const FleetVerb&) = delete;
    FleetVerb& operator=(const FleetVerb&) = delete;
    virtual ~FleetVerb() = default;

    virtual int run() const = 0; // the exit code

    static std::string num(const updraft::base::Json& v) { return std::to_string(v.asInt()); }

    static int fail(const std::string& why);

    static std::string padded(std::string s, std::size_t width)
    {
        return s.size() < width ? s + std::string(width - s.size(), ' ') : s;
    }

    static void printJson(const updraft::base::Json& j);
    // Says so when the server removed what was asked for, instead of showing nothing.
    static bool saidRemoved(const updraft::base::Json& answer, const char* what);

protected:
    std::string condition() const; // --where, or --tag as a condition; "" for neither
    std::optional<updraft::base::Json> found(const std::string& where, std::string* why) const;
    static std::string summary(const updraft::base::Json& r);
    SecondApproval::Call admin() const;

    const updraft::base::CommandLine& m_p;
    Admin m_admin;
};
