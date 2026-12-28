#include "updraft/sealed/Handshake.h"

#include "ChannelBytes.h"
#include "updraft/base/Crypto.h"
#include "updraft/sealed/Hello.h"
#include "updraft/sealed/SecureChannel.h"

#include <sodium.h>
#include <cstdio>

namespace updraft::sealed
{

namespace
{

constexpr std::string_view kMagic = "UDSK\x01"; // and the protocol's version

}

// This library may have its own copy of libsodium (it is linked statically on Windows), so it starts it itself.
bool Handshake::sodiumReady()
{
    static const bool ok = sodium_init() >= 0;

    return ok;
}

Handshake::KeyPair Handshake::KeyPair::make()
{
    sodiumReady();

    KeyPair pair{ std::string(crypto_kx_PUBLICKEYBYTES, '\0'), std::string(crypto_kx_SECRETKEYBYTES, '\0') };

    crypto_kx_keypair(ChannelBytes::u(pair.publicKey), ChannelBytes::u(pair.secretKey));
    return pair;
}

Handshake::KeyPair::~KeyPair()
{
    sodium_memzero(secretKey.data(), secretKey.size());
}

Handshake::KeyPair Handshake::KeyPair::of(std::string secretKey)
{
    if (!sodiumReady() || secretKey.size() != crypto_kx_SECRETKEYBYTES)
    {
        return {};
    }

    KeyPair pair{ std::string(crypto_kx_PUBLICKEYBYTES, '\0'), std::move(secretKey) };

    return crypto_scalarmult_base(ChannelBytes::u(pair.publicKey), ChannelBytes::u(pair.secretKey)) == 0 ? pair
                                                                                                         : KeyPair{};
}

std::string Handshake::encode(const Hello& h)
{
    return std::string(kMagic) + h.hostKey + h.machineKey + h.signature;
}

std::optional<Hello> Handshake::decode(std::string_view b)
{
    if (b.size() != kMagic.size() + 32 + 32 + 64 || b.substr(0, kMagic.size()) != kMagic)
    {
        return std::nullopt;
    }

    b.remove_prefix(kMagic.size());

    return Hello
    {
        std::string(b.substr(0, 32)),
        std::string(b.substr(32, 32)),
        std::string(b.substr(64))
    };
}

std::optional<Handshake::Keys> Handshake::host(const KeyPair& mine, std::string_view viewerKey,
                                               std::string_view transcript)
{
    std::string receive(crypto_kx_SESSIONKEYBYTES, '\0');
    std::string send = receive;

    if (!sodiumReady() || viewerKey.size() != crypto_kx_PUBLICKEYBYTES ||
        crypto_kx_server_session_keys(ChannelBytes::u(receive), ChannelBytes::u(send), ChannelBytes::u(mine.publicKey),
                                      ChannelBytes::u(mine.secretKey), ChannelBytes::u(viewerKey)) != 0)
    {
        return std::nullopt;
    }

    return derive(std::move(send), std::move(receive), true, transcript);
}

std::optional<Handshake::Keys> Handshake::viewer(const KeyPair& mine, std::string_view hostKey,
                                                 std::string_view transcript)
{
    std::string receive(crypto_kx_SESSIONKEYBYTES, '\0');
    std::string send = receive;

    if (!sodiumReady() || hostKey.size() != crypto_kx_PUBLICKEYBYTES ||
        crypto_kx_client_session_keys(ChannelBytes::u(receive), ChannelBytes::u(send), ChannelBytes::u(mine.publicKey),
                                      ChannelBytes::u(mine.secretKey), ChannelBytes::u(hostKey)) != 0)
    {
        return std::nullopt;
    }

    return derive(std::move(send), std::move(receive), false, transcript);
}

// The code comes from the shared secret, not from anything the relay sees, so the relay cannot aim for the same one.
Handshake::Keys Handshake::derive(std::string send, std::string receive, bool host, std::string_view transcript)
{
    const std::string context = base::Crypto::sha256(transcript);
    const std::string& toViewer = host ? send : receive;
    const std::string& toHost = host ? receive : send;
    std::string digest(crypto_generichash_BYTES, '\0');
    const std::string input = "updraft-desk-code-v1" + context + toHost;

    crypto_generichash(ChannelBytes::u(digest), digest.size(), ChannelBytes::u(input), input.size(),
                       ChannelBytes::u(toViewer), toViewer.size());

    std::uint64_t n = 0;

    for (int i = 0; i < 8; ++i)
    {
        n = (n << 8) | static_cast<unsigned char>(digest[std::size_t(i)]);
    }

    char code[8];

    std::snprintf(code, sizeof code, "%06u", unsigned(n % 1000000));

    return Keys
    {
        SecureChannel(std::move(send), std::move(receive), context),
        code
    };
}

} // namespace updraft::sealed
