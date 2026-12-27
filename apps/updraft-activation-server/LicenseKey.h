// +--------------------------------------------------------------------------------------------------+
// | File:        LicenseKey.h                                                                        |
// | Description: A license key with its edition, seats, expiry and the machines that have activated  |
// |              it.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Activation.h"
#include "updraft/base/Json.h"

#include <string>
#include <vector>

struct LicenseKey
{
    // product: "" = any product
    std::string key;
    std::string edition;
    std::string product;
    int seats = 1;
    std::string expires; // YYYY-MM-DD; "" = never
    bool revoked = false;
    updraft::base::Json values = updraft::base::Json::Object{}; // extra values handed to the installer
    std::vector<Activation> activations;
};
