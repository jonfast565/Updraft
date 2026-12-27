// +--------------------------------------------------------------------------------------------------+
// | File:        ActivationClient.h                                                                  |
// | Description: One request to an activation server (protocol: docs/uds-grammar.md, "License        |
// |              activation"): POST {product, version, key, machine_id, platform, language, nonce}   |
// |              as JSON 200 {ok, message, nonce, values:{NAME: value}}, or a CarriedProof of kind   |
// |              `activation` with that as its text.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/HttpCall.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/HttpResponse.h"
#include "updraft/setup/ActivationOutcome.h"
#include "updraft/setup/Export.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::setup
{

// One request to an activation server (protocol: docs/uds-grammar.md, "License activation"):
//   POST {product, version, key, machine_id, platform, language, nonce} as JSON
//   200  {ok, message, nonce, values:{NAME: value}}, or a CarriedProof of kind `activation` with that as its text.
//   Where the
//        setup knows its publisher's root certificate, it has to be one, by an account with the right `activation`.
// The answer must repeat the request's random nonce, so a recorded answer cannot be replayed.
class UPDRAFT_SETUP_EXPORT ActivationClient
{
public:
    struct Request
    {
        std::string url;
        std::string product;
        std::string version;
        std::string key;
        std::string platform;
        std::string language;
        std::string rootKey;              // 32 raw bytes; "" = answers are not signature-checked
        std::vector<std::string> outVars; // the values the script accepts
        int timeoutSec = 20;
        // Deactivation (uninstall): url is the /deactivate address, and the key is identified only by its SHA-256
        // (the install record never keeps the key itself).
        bool deactivate = false;
        std::string keySha256;
    };

    // Requests go through `http` (not owned; it must outlive this client).
    explicit ActivationClient(io::HttpClient& http);
    ~ActivationClient(); // abandons a request still running: `done` is not called
    ActivationClient(const ActivationClient&) = delete;
    ActivationClient& operator=(const ActivationClient&) = delete;

    // Asynchronous: `done` is called once, from the HTTP client's handlers. A request already running is abandoned.
    void start(const Request& r, std::function<void(const ActivationOutcome&)> done);

    bool running() const { return m_call != nullptr; }

    // Blocking (silent installs): its own event loop and HTTP client, until the answer or the timeout.
    static ActivationOutcome run(const Request& r);

    // The machine id sent to the server: per product, so ids cannot be matched across products.
    static std::string machineIdFor(const std::string& product);
    // "ABCD…WXYZ": how a key appears in logs.
    static std::string maskKey(const std::string& key);
    static std::string keyHash(const std::string& key); // what the record keeps and deactivation sends

private:
    // What came back: the response head and at most kMaxAnswer bytes of body (more and it stops reading).
    struct Answer
    {
        io::HttpResponse head;
        std::string body;
        bool tooLarge = false;
    };

    static bool allowedUrl(const std::string& text);
    static std::string cleanMessage(const std::string& s);
    static ActivationOutcome outcome(ActivationOutcome::Status st, const std::string& message);
    static std::string numberText(double d);

    static std::string requestBody(const Request& r, const std::string& nonce);
    void finish(const ActivationOutcome& o);
    ActivationOutcome evaluate(const base::Error* error, bool timedOut) const;
    static ActivationOutcome evaluateBody(const Request& r, const std::string& nonce, const std::string& text);

    io::HttpClient& m_http;
    std::shared_ptr<io::HttpCall> m_call; // the request running, if any
    Answer m_answer;
    Request m_req;
    std::string m_nonce;
    std::function<void(const ActivationOutcome&)> m_done;
};

} // namespace updraft::setup
