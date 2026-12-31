// +--------------------------------------------------------------------------------------------------+
// | File:        TrustCommand.h                                                                      |
// | Description: updraftctl fleet trust [ROOT.pem] [--server URL]: the root certificate this         |
// |              computer goes by, and who may do what.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/CertVerb.h"

#include <string>
#include <vector>

// updraftctl fleet trust [ROOT.pem] [--server URL]: the root certificate this computer goes by, and who may do what.
class TrustCommand
{
public:
    static int run(const std::vector<std::string>& args, const CertVerb::World& world);
};
