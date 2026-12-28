#include "updraft/sealed/SecureChannel.h"

#include "ChannelBytes.h"

#include <sodium.h>
#include <cstdio>
#include <cstddef>

namespace updraft::sealed
{

namespace
{

constexpr std::size_t kCounter = 8;

}

// The counter is the nonce: each key seals each counter once.
std::string SecureChannel::nonceFor(std::uint64_t n)
{
    std::string out(crypto_aead_xchacha20poly1305_ietf_NPUBBYTES, '\0');

    for (std::size_t i = 0; i < kCounter; ++i)
    {
        out[i] = char(n >> (8 * i));
    }

    return out;
}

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

    crypto_aead_xchacha20poly1305_ietf_encrypt(ChannelBytes::u(out) + kCounter, &size, ChannelBytes::u(plain),
                                               plain.size(), ChannelBytes::u(m_context), m_context.size(), nullptr,
                                               ChannelBytes::u(nonce), ChannelBytes::u(m_sendKey));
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
    if (crypto_aead_xchacha20poly1305_ietf_decrypt(
            ChannelBytes::u(out), &size, nullptr, ChannelBytes::u(record) + kCounter, record.size() - kCounter,
            ChannelBytes::u(m_context), m_context.size(), ChannelBytes::u(nonce), ChannelBytes::u(m_receiveKey)) != 0)
    {
        return std::nullopt;
    }

    ++m_received;
    return out;
}

} // namespace updraft::sealed
