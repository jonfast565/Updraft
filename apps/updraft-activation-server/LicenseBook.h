#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

struct Activation {
    std::string machine, product, version, platform;
    std::optional<updraft::base::TimePoint> when;   // absent when a stored one could not be read
};

struct LicenseKey {
    std::string key, edition, product;   // product: "" = any product
    int seats = 1;
    std::string expires;                 // YYYY-MM-DD; "" = never
    bool revoked = false;
    updraft::base::Json values = updraft::base::Json::Object{};   // extra values handed to the installer
    std::vector<Activation> activations;
};

// The keys and their activations, and the JSON file they live in ({"keys": [...]}, as keyJson() writes them).
class LicenseBook {
public:
    using Json = updraft::base::Json;
    std::map<std::string, LicenseKey> keys;

    bool load(const std::string &file, std::string *err);   // a missing file is an empty book
    bool save(const std::string &file) const;
    static Json keyJson(const LicenseKey &k);
    // A real calendar date written YYYY-MM-DD, and today's date on this machine's clock in the same form.
    static bool isDate(const std::string &text);
    static std::string today();
    // QJsonValue::toInt's rule: an integral number in int range, else `def`.
    static int intOr(const Json &v, int def);

private:
    static LicenseKey keyFrom(const Json &o);
};
