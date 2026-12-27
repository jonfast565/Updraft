// +--------------------------------------------------------------------------------------------------+
// | File:        AlertSettings.h                                                                     |
// | Description: What the fleet server raises an alert for, whom it tells and when.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// What the fleet server raises an alert for, whom it tells and when. The server keeps it and the console's form edits
// it; both ask problem() about each field. The two secrets only ever go to the server: what it answers has
// "password_set" and "secret_set" instead.
struct UPDRAFT_FLEET_EXPORT AlertSettings
{
    static constexpr int kMaxMinutes = 7 * 24 * 60;
    static constexpr int kLeastSilentMinutes = 5; // a line that is made anew takes a moment
    static constexpr std::size_t kMaxRules = 200;
    static constexpr std::size_t kMaxReceivers = 20;
    static constexpr std::size_t kMaxSecret = 512;
    static constexpr std::size_t kLeastWebhookSecret = 16;

    // a machine nobody hears from
    struct Contact
    {
        bool on = false;
        int minutes = 30;
        std::string tag; // only machines with it; "" = all
        bool operator==(const Contact&) const = default;
    } contact;

    // a compliance rule that fails
    struct Rule
    {
        std::string rule;
        int minutes = 0; // only after it failed that long
        bool operator==(const Rule&) const = default;
    };

    std::vector<Rule> rules;
    bool help = false;   // somebody at a machine asks for help and nobody took it yet
    bool rights = false; // somebody administers a machine for a time, or kept those rights
    bool trust =
        true; // a machine refuses the trust file, or still has an old one after a day: it trusts who was revoked

    // the server's own clock; what happens meanwhile is told afterwards
    struct Quiet
    {
        bool on = false;
        std::string from = "22:00";
        std::string to = "07:00";
        bool operator==(const Quiet&) const = default;
    } quiet;

    struct UPDRAFT_FLEET_EXPORT Mail
    {
        bool on = false;
        std::string server;
        int port = 587;
        std::string security = "starttls"; // "starttls", "tls", or "none" to this computer
                                           // "" = without signing in
        std::string user;
        std::string password;
        bool passwordSet = false; // the server has one
        std::string from;
        std::vector<std::string> to;
        bool operator==(const Mail&) const = default;

        bool sameAccount(const Mail& o) const
        {
            return server == o.server && port == o.port && security == o.security && user == o.user;
        }
    } mail;

    struct Webhook
    {
        bool on = false;
        std::string url;
        std::string secret;
        bool secretSet = false;
        bool operator==(const Webhook&) const = default;
    } webhook;

    enum class Field
    {
        ContactMinutes,
        ContactTag,
        QuietFrom,
        QuietTo,
        MailServer,
        MailPort,
        MailSecurity,
        MailUser,
        MailPassword,
        MailFrom,
        MailTo,
        WebhookUrl,
        WebhookSecret,
        Count
    };
    std::string problem(Field f) const; // "" = fine; a field of something switched off is fine
    std::string problem() const;        // the first one
    static std::string minutesProblem(int minutes, int least = 0);
    static std::string
    webhookProblem(const std::string& url); // https, or http to this computer; never repeats the address
    static std::optional<int> minuteOfDay(std::string_view time); // "07:30" -> 450
    bool quietAt(int minuteOfDay) const;                          // from 22:00 to 07:00 goes over midnight

    bool anything() const { return contact.on || !rules.empty() || help || rights || trust; }

    base::Json toJson(bool secrets) const; // with the secrets only to the server, or to its own store
    static std::optional<AlertSettings> read(const base::Json& j, std::string* why);
    // The secrets that were left out, from what is stored. A password stays only with the account it was given for:
    // with another server it would be handed to whoever runs that one.
    void keepSecrets(const AlertSettings& stored);

    bool operator==(const AlertSettings&) const = default;

    static bool plainText(const std::string& s, std::size_t most);
    static void readRules(const base::Json& list, AlertSettings* out, std::string* why);

private:
    std::string quietEndProblem() const;
    std::string webhookSecretProblem() const;
    std::string receiversProblem() const;
    std::string mailProblem(Field f) const; // of the fields of `mail`, when it is on
    static void readMail(const base::Json& o, Mail* out, std::string* why);
};

} // namespace updraft::fleet
