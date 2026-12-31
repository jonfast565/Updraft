// +--------------------------------------------------------------------------------------------------+
// | File:        AlertTeller.h                                                                       |
// | Description: Tells the receivers, by mail and webhook, what was raised and what is over, and     |
// |              tries again what didn't get through.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AlertMessage.h"
#include "AlertSender.h"
#include "AlertStore.h"
#include "AlertWords.h"
#include "AuditLog.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/AlertSettings.h"

#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

// Tells the receivers, by mail and webhook, what was raised and what is over, and tries again what didn't get through.
class AlertTeller
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    using AlertSettings = updraft::fleet::AlertSettings;
    static constexpr std::chrono::minutes kBetween{ 5 }; // two messages to one receiver

    AlertTeller(AlertStore& store, AuditLog& audit, const AlertWords& words, const AlertSettings& settings,
                std::function<void()> changed, const AlertSender::Options& sender)
        : m_store(store),
          m_audit(audit),
          m_words(words),
          m_settings(settings),
          m_changed(std::move(changed)),
          m_sender(std::make_unique<AlertSender>(sender))
    {}

    void takeResults(TimePoint now); // how sending went
    void tell(int which, TimePoint now);

    bool send(AlertSender::Job job) { return m_sender->send(std::move(job)); } // false: too many wait

    void startOver(); // the settings changed: what didn't get through before says nothing now
    bool stuck() const;
    void addTrouble(Json* out) const; // why a receiver can't be told

private:
    using Alert = AlertStore::Alert;

    struct Receiver
    {
        explicit Receiver(const char* column)
            : name(column)
        {}

        const char* name; // the column in `alerts`
        bool busy = false;
        TimePoint next{};
        int failures = 0;
        std::string trouble;
        std::vector<Alert> sent; // on its way
    };

    struct Result
    {
        int receiver;
        std::string why;
    };

    AlertStore& m_store;
    AuditLog& m_audit;
    const AlertWords& m_words;
    const AlertSettings& m_settings;
    std::function<void()> m_changed;
    Receiver m_receivers[2]{ Receiver("mail"), Receiver("webhook") };
    std::mutex m_resultLock;
    std::vector<Result> m_results;
    std::unique_ptr<AlertSender> m_sender; // last: its thread adds results
};
