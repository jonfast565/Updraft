// +--------------------------------------------------------------------------------------------------+
// | File:        QtKeys.h                                                                            |
// | Description: An Ed25519 key pair as the GUI suites hand it to Qt code (raw bytes in QByteArray). |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Crypto.h"

#include <QByteArray>

namespace updraft::test
{

// An Ed25519 key pair as the GUI suites hand it to Qt code (raw bytes in QByteArray).
class QtKeys
{
public:
    struct Pair
    {
        QByteArray publicKey;
        QByteArray secretKey;
    };

    static Pair generate()
    {
        const auto k = base::Crypto::generateKeyPair();
        return { QByteArray::fromStdString(k.publicKey), QByteArray::fromStdString(k.secretKey) };
    }
};

} // namespace updraft::test
