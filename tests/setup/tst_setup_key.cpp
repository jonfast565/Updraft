// An installer built with a publisher key (CMake UPDRAFT_SETUP_PUBLIC_KEY) refuses every package that is not signed by
// it. This test links a copy of the setup library compiled with a throwaway test key (tests/CMakeLists.txt).
#include "SetupFixture.h"
#include "updraft/core/QtText.h"
#include "updraft/core/Crypto.h"
#include "updraft/package/PackageSignature.h"
#include "updraft/setup/SetupOptions.h"
#include "updraft/setup/SetupSession.h"

#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>

using namespace updraft;
using namespace updraft::setup;

namespace {
// test-only key pair; the public half is compiled into the library under test
const QByteArray kPub = "Ji+QHnw81A8CDX2XBhlxfBSW1vgU4Tyx8GjaGG+9QMs=";
const QByteArray kSecret = "6O0cDX48oB+/FhVvdCdEsW4cDOf5P0y/xuQDyLxW9iUmL5AefDzUDwINfZcGGXF8FJbW+BThPLHwaNoYb71Ayw==";

QString sha(const QString &path, qint64 *size)
{
    QFile f(path);
    f.open(QIODevice::ReadOnly);
    *size = f.size();
    return QString::fromLatin1(QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex());
}
bool put(const QString &path, const QByteArray &data)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(data) == data.size();
}
}

class TstSetupKey : public QObject {
    QTemporaryDir m_dir;
    QString root, upkg, hash;
    qint64 size = 0;

    QString load(SetupOptions o)
    {
        o.sandbox = updraft::test::u8(root + "/sb");
        SetupSession s(o);
        std::string err;
        return updraft::test::q(s.load(&err) ? "ok:" + s.packageTrust() : err);
    }

public:
    void initTestCase()
    {
        root = m_dir.path();
        upkg = root + "/hello.upkg";
        QString why;
        REQUIRE_MESSAGE(buildHelloPackage(upkg, &why), qPrintable(why));
        hash = sha(upkg, &size);
        UPDRAFT_COMPARE(QByteArray::fromStdString(SetupOptions::builtInPublicKey()), kPub);
    }

    void builtInKeyIsRequired()
    {
        SetupOptions o;
        o.package = updraft::test::u8(upkg);
        QFile::remove(upkg + ".sig");
        REQUIRE(load(o).contains("not signed"));
        // a --sha256 from the command line is no substitute for a signature
        o.expectedSha256 = updraft::test::u8(hash);
        REQUIRE(load(o).contains("not signed"));
        o.expectedSha256.clear();

        REQUIRE(put(upkg + ".sig", QtBytes::fromStd(pkg::PackageSignature::sign((hash).toStdString(), size, QtBytes::view(*crypto::fromBase64(kSecret, 64))))));
        UPDRAFT_COMPARE(load(o), QStringLiteral("ok:signature"));

        // another key may not take over, not even when the package is signed by it
        const auto other = crypto::generateKeyPair();
        o.publicKey = updraft::test::u8(crypto::toBase64(other.publicKey));
        REQUIRE(load(o).contains("only trusts its built-in"));
        o.publicKey = updraft::test::u8(QString::fromUtf8(kPub));                       // naming the built-in key itself is fine
        UPDRAFT_COMPARE(load(o), QStringLiteral("ok:signature"));
        o.publicKey.clear();

        REQUIRE(put(upkg + ".sig", QtBytes::fromStd(pkg::PackageSignature::sign((hash).toStdString(), size, QtBytes::view(other.secretKey)))));
        REQUIRE(load(o).contains("not valid for the publisher key"));
        REQUIRE(put(upkg + ".sig", QtBytes::fromStd(pkg::PackageSignature::sign((QString(64, u'0')).toStdString(), size, QtBytes::view(*crypto::fromBase64(kSecret, 64))))));
        REQUIRE(load(o).contains("different package"));
        // a manifest/policy signature by the same key is not a package signature
        const QByteArray manifest = "{\"product\":\"x\"}";            // a .sig as release/policy write them
        REQUIRE(put(upkg + ".sig", crypto::toBase64(crypto::sign(manifest, *crypto::fromBase64(kSecret, 64))).toUtf8() + "\n"));
        REQUIRE(load(o).contains("not a package signature"));
    }

    void embeddersVouchWithTheManifestHash()
    {
        SetupOptions o;
        o.package = updraft::test::u8(upkg);
        QFile::remove(upkg + ".sig");
        o.trustedSha256 = updraft::test::u8(hash);                                       // the agent: hash from a signed manifest
        UPDRAFT_COMPARE(load(o), QStringLiteral("ok:manifest"));
        o.trustedSha256 = updraft::test::u8(QString(64, u'1'));
        REQUIRE(load(o).contains("signed manifest says"));
    }
};

UPDRAFT_CASE(TstSetupKey, builtInKeyIsRequired)
UPDRAFT_CASE(TstSetupKey, embeddersVouchWithTheManifestHash)
