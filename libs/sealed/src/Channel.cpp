#include "updraft/sealed/Channel.h"

#include "updraft/base/Crypto.h"

#include <sodium.h>

#include <cstdio>

namespace updraft::sealed
{

namespace
{

const unsigned char* u(std::string_view s)
{
    return reinterpret_cast<const unsigned char*>(s.data());
}

unsigned char* u(std::string& s)
{
    return reinterpret_cast<unsigned char*>(s.data());
}

// This library may have its own copy of libsodium (it is linked statically on Windows), so it starts it itself.
bool sodiumReady()
{
    static const bool ok = sodium_init() >= 0;
    return ok;
}

constexpr std::size_t kCounter = 8;
constexpr std::string_view kMagic = "UDSK\x01"; // and the protocol's version

// The counter is the nonce: each key seals each counter once.
std::string nonceFor(std::uint64_t n)
{
    std::string out(crypto_aead_xchacha20poly1305_ietf_NPUBBYTES, '\0');

    for (std::size_t i = 0; i < kCounter; ++i)
    {
        out[i] = char(n >> (8 * i));
    }

    return out;
}

} // namespace

SecureChannel::SecureChannel(std::string sendKey, std::string receiveKey, std::string context)
    : m_sendKey(std::move(sendKey)),
      m_receiveKey(std::move(receiveKey)),
      m_context(std::move(context))
{}

SecureChannel::~SecureChannel()
{
    sodium_memzero(m_sendKey.data(), m_sendKey.size());
    sodium_memzero(m_receiveKey.data(), m_receiveKey.size());
}

std::string SecureChannel::seal(std::string_view plain)
{
    const std::string nonce = nonceFor(m_sent++);
    std::string out(kCounter + plain.size() + crypto_aead_xchacha20poly1305_ietf_ABYTES, '\0');
    out.replace(0, kCounter, nonce, 0, kCounter);
    unsigned long long size = 0;
    crypto_aead_xchacha20poly1305_ietf_encrypt(u(out) + kCounter, &size, u(plain), plain.size(), u(m_context),
                                               m_context.size(), nullptr, u(nonce), u(m_sendKey));
    return out;
}

std::optional<std::string> SecureChannel::open(std::string_view record)
{
    constexpr std::size_t kOverhead = kCounter + crypto_aead_xchacha20poly1305_ietf_ABYTES;
    const std::string nonce = nonceFor(m_received);

    if (record.size() < kOverhead || m_receiveKey.empty() ||
        record.substr(0, kCounter) != std::string_view(nonce).substr(0, kCounter))
    {
        return std::nullopt;
    }

    std::string out(record.size() - kOverhead, '\0');

    unsigned long long size = 0;
    if (crypto_aead_xchacha20poly1305_ietf_decrypt(u(out), &size, nullptr, u(record) + kCounter,
                                                   record.size() - kCounter, u(m_context), m_context.size(), u(nonce),
                                                   u(m_receiveKey)) != 0)
    {
        return std::nullopt;
    }

    ++m_received;
    return out;
}

Handshake::KeyPair Handshake::KeyPair::make()
{
    sodiumReady();
    KeyPair k{ std::string(crypto_kx_PUBLICKEYBYTES, '\0'), std::string(crypto_kx_SECRETKEYBYTES, '\0') };
    crypto_kx_keypair(u(k.publicKey), u(k.secretKey));
    return k;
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

    KeyPair k{ std::string(crypto_kx_PUBLICKEYBYTES, '\0'), std::move(secretKey) };
    return crypto_scalarmult_base(u(k.publicKey), u(k.secretKey)) == 0 ? k : KeyPair{};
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
    std::string receive(crypto_kx_SESSIONKEYBYTES, '\0'), send = receive;

    if (!sodiumReady() || viewerKey.size() != crypto_kx_PUBLICKEYBYTES ||
        crypto_kx_server_session_keys(u(receive), u(send), u(mine.publicKey), u(mine.secretKey), u(viewerKey)) != 0)
    {
        return std::nullopt;
    }

    return derive(std::move(send), std::move(receive), true, transcript);
}

std::optional<Handshake::Keys> Handshake::viewer(const KeyPair& mine, std::string_view hostKey,
                                                 std::string_view transcript)
{
    std::string receive(crypto_kx_SESSIONKEYBYTES, '\0'), send = receive;

    if (!sodiumReady() || hostKey.size() != crypto_kx_PUBLICKEYBYTES ||
        crypto_kx_client_session_keys(u(receive), u(send), u(mine.publicKey), u(mine.secretKey), u(hostKey)) != 0)
    {
        return std::nullopt;
    }

    return derive(std::move(send), std::move(receive), false, transcript);
}

// The code comes from the shared secret, not from anything the relay sees, so the relay cannot aim for the same one.
Handshake::Keys Handshake::derive(std::string send, std::string receive, bool host, std::string_view transcript)
{
    const std::string context = base::Crypto::sha256(transcript);
    const std::string &toViewer = host ? send : receive, &toHost = host ? receive : send;
    std::string digest(crypto_generichash_BYTES, '\0');
    const std::string input = "updraft-desk-code-v1" + context + toHost;
    crypto_generichash(u(digest), digest.size(), u(input), input.size(), u(toViewer), toViewer.size());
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
