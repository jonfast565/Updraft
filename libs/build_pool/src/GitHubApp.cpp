#include "updraft/build_pool/GitHubApp.h"

#include "Handles.h"
#include "MdFree.h"
#include "updraft/base/Base64Url.h"
#include "updraft/base/Json.h"

#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <algorithm>

namespace updraft::build_pool
{

using base::Base64Url;
using base::Json;

namespace
{

constexpr std::size_t kLongestKey = 16 * 1024;
constexpr int kLeastBits = 2048;

// Without this OpenSSL would ask for a password at the terminal.
int noPassword(char*, int, int, void*)
{
    return 0;
}

tls::Handles::Key readKey(std::string_view pem)
{
    if (pem.empty() || pem.size() > kLongestKey)
    {
        return {};
    }

    const tls::Handles::Bio in(BIO_new_mem_buf(pem.data(), int(pem.size())));
    tls::Handles::Key key(in ? PEM_read_bio_PrivateKey(in.get(), nullptr, &noPassword, nullptr) : nullptr);

    ERR_clear_error();

    return key && EVP_PKEY_base_id(key.get()) == EVP_PKEY_RSA ? std::move(key) : tls::Handles::Key();
}

std::string signRs256(EVP_PKEY* key, std::string_view text)
{
    const std::unique_ptr<EVP_MD_CTX, MdFree> context(EVP_MD_CTX_new());
    const auto* data = reinterpret_cast<const unsigned char*>(text.data());
    std::size_t size = 0;

    if (!context || EVP_DigestSignInit(context.get(), nullptr, EVP_sha256(), nullptr, key) != 1 ||
        EVP_DigestSign(context.get(), nullptr, &size, data, text.size()) != 1)
    {
        return {};
    }

    std::string out(size, '\0');

    if (EVP_DigestSign(context.get(), reinterpret_cast<unsigned char*>(out.data()), &size, data, text.size()) != 1)
    {
        return {};
    }

    out.resize(size);

    return out;
}

}

bool GitHubApp::validId(std::string_view id)
{
    const auto good = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.';
    };

    return !id.empty() && id.size() <= 64 && std::ranges::all_of(id, good);
}

std::string GitHubApp::keyProblem(std::string_view pem)
{
    const auto key = readKey(pem);

    if (!key)
    {
        return "this is not the private key of a GitHub App (a .pem file that begins with BEGIN RSA PRIVATE KEY)";
    }

    return EVP_PKEY_bits(key.get()) < kLeastBits ? "this key is too short" : "";
}

// GitHub takes a token of at most ten minutes, and wants it to begin a minute ago in case the clocks differ.
std::string GitHubApp::token(base::TimePoint now) const
{
    const auto key = readKey(m_key);

    if (!key)
    {
        return {};
    }

    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
    const std::string head = Json().set("alg", "RS256").set("typ", "JWT").dump();
    const std::string body =
        Json().set("iat", double(seconds - 60)).set("exp", double(seconds + 8 * 60)).set("iss", m_id).dump();
    const std::string text = Base64Url::encode(head) + "." + Base64Url::encode(body);
    const std::string signature = signRs256(key.get(), text);

    return signature.empty() ? std::string() : text + "." + Base64Url::encode(signature);
}

} // namespace updraft::build_pool
