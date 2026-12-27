// +--------------------------------------------------------------------------------------------------+
// | File:        OutputCheck.h                                                                       |
// | Description: Checks that the signature over a machine's output is by one of its own keys.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/DocumentKind.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Signature.h"

#include <algorithm>
#include <vector>

namespace updraft
{

class OutputCheck
{
public:
    static bool byOneOf(const std::vector<std::string>& keys, const std::string& signature, const std::string& text)
    {
        const auto matches = [&](const std::string& k)
        {
            return Signature{ KeyFingerprint::of(k), signature }.verify(DocumentKind::Output, text, k);
        };

        return std::any_of(keys.begin(), keys.end(), matches);
    }
};

} // namespace updraft
