#include "updraft/legacy/Catalogue.h"

#include "updraft/legacy/Files.h"
#include "updraft/model/Signatures.h"

#include <utility>

namespace updraft::legacy
{

namespace
{

constexpr const char* kFile = "catalog.jsn";
constexpr const char* kSignature = "catalog.sig";

}

void Catalogue::load()
{
    std::string why;

    if (!Files::exists(m_host, path(kFile)))
    {
        return;
    }

    const auto bytes = Files::read(m_host, path(kFile), Catalog::kMaxBytes, &why);
    const auto signature = bytes ? Files::read(m_host, path(kSignature), Signatures::kMaxBytes, &why) : std::nullopt;

    if (!signature || !m_keeper.restore(*bytes))
    {
        return; // it is fetched again
    }

    m_file = { *bytes, *signature };
    judge();
}

std::string Catalogue::fetch()
{
    const auto file = Release::catalogue(m_host, m_config, m_file);

    if (!file)
    {
        return file.error().kind == base::Error::Kind::NotFound ? std::string() : file.error().message;
    }

    const std::string why = take(*file);

    judge();
    return why;
}

// A computer that stops in between has a file that is not the one it accepted, and fetches it again.
std::string Catalogue::take(const Release::Signed& file)
{
    std::string why = m_keeper.take(file.bytes, file.signature, m_host.now());

    if (!why.empty() || (file.bytes == m_file.bytes && file.signature == m_file.signature))
    {
        return why;
    }

    m_file = file;

    for (const auto& [name, bytes] : { std::pair{ kFile, &file.bytes }, std::pair{ kSignature, &file.signature } })
    {
        m_host.remove(path(name));

        if (!Files::write(m_host, path(name), *bytes, &why))
        {
            return why;
        }
    }

    return {};
}

void Catalogue::judge()
{
    const CheckedGrants& known = m_state.checked;
    const bool all = known.good.empty() || !known.counts(m_trust.serial(), m_host.now());
    if (const Catalog* catalog = current(); catalog && all && !catalog->packages.empty())
    {
        m_host.working("Checking the software catalogue");
    }

    m_keeper.judge(m_host.now()); // why a grant doesn't count is said with it
}

} // namespace updraft::legacy
