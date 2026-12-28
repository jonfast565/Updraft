// +--------------------------------------------------------------------------------------------------+
// | File:        SignedWith.h                                                                        |
// | Description: Whether exactly this key signed a document, for a suite that has a key and no       |
// |              fleet.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Whether exactly this key signed a document: for a suite that has a key and no fleet.
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Signatures.h"

#include <string>
#include <string_view>

namespace updraft::test
{

class SignedWith
{
public:
    static bool key(std::string_view publicKey, DocumentKind kind, std::string_view document, std::string_view sigFile)
    {
        std::string why;
        const auto signatures = Signatures::parse(sigFile, &why);

        return signatures && signatures->list.size() == 1 && signatures->list.front().verify(kind, document, publicKey);
    }
};

} // namespace updraft::test
