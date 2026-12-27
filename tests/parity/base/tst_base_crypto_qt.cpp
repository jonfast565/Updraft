#include "updraft/base/Crypto.h"

#include "updraft/base/LegacyDigest.h"

#include <QCryptographicHash>
#include "Test.h"
#include <QtCore>

using updraft::base::Crypto;

class TstBaseCrypto : public QObject
{
public:
    // Every length around the 56/64-byte padding boundaries against Qt.
    void legacyDigestsMatchQtAtEveryLength()
    {
        using updraft::base::LegacyDigest;

        for (int n = 0; n < 300; ++n)
        {
            std::string data;

            for (int i = 0; i < n; ++i)
            {
                data += char((i * 131 + n) & 0xff);
            }

            const QByteArray q = QByteArray::fromStdString(data);
            UPDRAFT_COMPARE(LegacyDigest::md5(data),
                            QCryptographicHash::hash(q, QCryptographicHash::Md5).toStdString());
            UPDRAFT_COMPARE(LegacyDigest::sha1(data),
                            QCryptographicHash::hash(q, QCryptographicHash::Sha1).toStdString());
        }
    }
};

UPDRAFT_CASE(TstBaseCrypto, legacyDigestsMatchQtAtEveryLength)
