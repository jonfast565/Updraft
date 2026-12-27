#include "Authenticode.h"

#include "Authorities.h"
#include "Clock.h"
#include "updraft/legacy/Paths.h"

#include <algorithm>
#include <memory>

#include <mbedtls/oid.h>

namespace updraft::legacy
{

namespace
{

template <std::size_t N>
constexpr std::string_view oid(const char (&s)[N])
{
    return { s, N - 1 };
}

constexpr std::string_view kIndirectData = oid("\x2B\x06\x01\x04\x01\x82\x37\x02\x01\x04"),
                           kProgram = oid("\x2B\x06\x01\x04\x01\x82\x37\x02\x01\x0F"),
                           kAnother = oid("\x2B\x06\x01\x04\x01\x82\x37\x02\x04\x01"),
                           kStamp = oid("\x2B\x06\x01\x04\x01\x82\x37\x03\x03\x01"),
                           kStampInfo = oid("\x2A\x86\x48\x86\xF7\x0D\x01\x09\x10\x01\x04"),
                           kOnlyWhileGood = oid(
                               "\x2B\x06\x01\x04\x01\x82\x37\x0A\x03\x0D"); // a time stamp does not make it last longer

std::uint32_t number(std::string_view s, std::size_t at, int bytes)
{
    std::uint32_t n = 0;

    for (int i = bytes; i-- > 0;)
    {
        n = n << 8 | static_cast<unsigned char>(s[at + std::size_t(i)]);
    }

    return n;
}

// The names in a certificate, as Windows writes them.
class Names
{
public:
    explicit Names(std::string_view der)
    {
        mbedtls_x509_crt_init(&m_certificate);
        m_known = mbedtls_x509_crt_parse_der_nocopy(&m_certificate, reinterpret_cast<const unsigned char*>(der.data()),
                                                    der.size()) == 0;
    }

    ~Names() { mbedtls_x509_crt_free(&m_certificate); }

    Names(const Names&) = delete;
    Names& operator=(const Names&) = delete;

    const mbedtls_x509_crt& certificate() const { return m_certificate; }

    std::string common() const
    {
        std::string last;

        for (const mbedtls_x509_name* n = first(); n; n = n->next)
        {
            if (key(*n) == "CN")
            {
                last = value(*n);
            }
        }

        return last;
    }

    // The last part first. "" when it has a part there is no short word for.
    std::string whole() const
    {
        std::string all;

        for (const mbedtls_x509_name* n = first(); n; n = n->next)
        {
            const std::string k = key(*n);

            if (k.empty())
            {
                return {};
            }

            all = k + "=" + quoted(value(*n)) + (all.empty() ? "" : ", ") + all;
        }

        return all;
    }

private:
    const mbedtls_x509_name* first() const { return m_known ? &m_certificate.subject : nullptr; }

    static std::string value(const mbedtls_x509_name& n)
    {
        return { reinterpret_cast<const char*>(n.val.p), n.val.len };
    }

    static std::string key(const mbedtls_x509_name& n)
    {
        const char* found = nullptr;

        if (mbedtls_oid_get_attr_short_name(&n.oid, &found) != 0)
        {
            return {};
        }

        const std::string k = found;
        return k == "ST" ? "S" : k == "emailAddress" ? "E" : k;
    }

    static std::string quoted(const std::string& v)
    {
        if (!v.empty() && v.find_first_of(",+=\"\n<>#;") == std::string::npos && v.front() != ' ' && v.back() != ' ')
        {
            return v;
        }

        std::string out = "\"";

        for (const char c : v)
        {
            out += c == '"' ? "\"\"" : std::string(1, c);
        }

        return out + "\"";
    }

    mbedtls_x509_crt m_certificate;
    bool m_known = false;
};

// "20260131235959Z", perhaps with parts of a second.
bool readTime(std::string_view s, mbedtls_x509_time* out)
{
    if (s.size() < 15 || s.back() != 'Z' ||
        !std::all_of(s.begin(), s.begin() + 14,
                     [](char c)
                     {
                         return c >= '0' && c <= '9';
                     }))
    {
        return false;
    }

    const auto digits = [s](std::size_t at, std::size_t n)
    {
        int v = 0;

        for (const char c : s.substr(at, n))
        {
            v = v * 10 + (c - '0');
        }

        return v;
    };

    *out = { digits(0, 4), digits(4, 2), digits(6, 2), digits(8, 2), digits(10, 2), digits(12, 2) };
    return true;
}

// When the signature was there already, says an authority for time.
bool stamped(const Cms& cms, Authorities& authorities, mbedtls_x509_time* when)
{
    for (const std::string_view one : cms.unsignedValues(kStamp))
    {
        const auto stamp = Cms::read(one);

        if (!stamp || stamp->type() != kStampInfo || !stamp->holds())
        {
            continue;
        }

        Der all(stamp->content()), info = all.in(Der::kSequence);
        info.take(Der::kInteger);
        info.take(Der::kOid);
        Der what = info.in(Der::kSequence);
        const mbedtls_md_type_t md = Cms::strong(what.in(Der::kSequence).take(Der::kOid));
        const std::string_view hash = what.take(Der::kOctets);
        info.take(Der::kInteger);
        mbedtls_x509_time t;

        if (!readTime(info.take(Der::kTime), &t) || info.bad() || md == MBEDTLS_MD_NONE ||
            Cms::hash(md, cms.signature()) != hash)
        {
            continue;
        }

        if (!authorities.problem(stamp->chain(), oid(MBEDTLS_OID_TIME_STAMPING), t, false).empty())
        {
            continue;
        }

        *when = t;
        return true;
    }

    return false;
}

} // namespace

// In order, a block at a time: a file here cannot be read from the middle.
bool Authenticode::walk(const std::string& file, const std::function<void(std::uint32_t, std::string_view)>& each)
{
    const auto in = m_host.open(file, false);

    if (!in)
    {
        return false;
    }

    constexpr std::size_t kBlock = 32 * 1024;
    const std::unique_ptr<char[]> block(new char[kBlock]);
    std::uint32_t at = 0;
    std::ptrdiff_t n = 0;

    while ((n = in->read(block.get(), kBlock)) > 0)
    {
        if (std::uint32_t(n) > UINT32_MAX - at)
        {
            return false;
        }

        each(at, { block.get(), std::size_t(n) });
        at += std::uint32_t(n);
        m_host.working({});
    }

    return n == 0;
}

std::string Authenticode::layout(const std::string& file, Layout* at, std::string* table)
{
    constexpr std::size_t kHead = 4096, kMostTable = 1 << 20;
    constexpr std::uint32_t kOptional = 24, kEntryIn32 = 128, kEntryIn64 = 144, kMachine32 = 0x10B, kMachine64 = 0x20B;
    const std::string cannot = "Its signature cannot be read";
    std::string head;
    std::uint32_t size = 0;
    const auto start = [&](std::uint32_t, std::string_view b)
    {
        if (head.size() < kHead)
        {
            head += b.substr(0, kHead - head.size());
        }

        size += std::uint32_t(b.size());
    };

    if (!walk(file, start) || head.size() < 64 || !head.starts_with("MZ"))
    {
        return cannot;
    }

    const std::uint32_t pe = number(head, 60, 4);

    if (pe > kHead || pe + kOptional + kEntryIn64 + 8 > head.size() ||
        head.compare(pe, 4, std::string_view("PE\0\0", 4)) != 0)
    {
        return cannot;
    }

    const std::uint32_t kind = number(head, pe + kOptional, 2),
                        entry = pe + kOptional + (kind == kMachine64 ? kEntryIn64 : kEntryIn32);

    if (kind != kMachine32 && kind != kMachine64)
    {
        return cannot;
    }

    constexpr std::uint32_t kSignatures = 4; // the fifth table; the count of tables is before the first
    if (number(head, entry - kSignatures * 8 - 4, 4) <= kSignatures)
    {
        return "The installer is not signed";
    }

    *at = { pe + kOptional + 64, entry, number(head, entry, 4) };
    const std::uint32_t length = number(head, entry + 4, 4);

    if (at->table == 0 || length == 0)
    {
        return "The installer is not signed";
    }

    if (length > kMostTable || at->table < entry + 8 || at->table > size || size - at->table != length)
    {
        return cannot; // it is the end of the file
    }

    const auto end = [&](std::uint32_t from, std::string_view b)
    {
        if (from + b.size() > at->table)
        {
            *table += b.substr(at->table > from ? at->table - from : 0);
        }
    };

    return walk(file, end) && table->size() == length ? std::string() : cannot;
}

std::string Authenticode::digest(const std::string& file, const Layout& at, mbedtls_md_type_t with)
{
    const mbedtls_md_info_t* info = mbedtls_md_info_from_type(with);
    mbedtls_md_context_t md;
    mbedtls_md_init(&md);
    bool ok = info && mbedtls_md_setup(&md, info, 0) == 0 && mbedtls_md_starts(&md) == 0;
    const auto add = [&](std::uint32_t from, std::string_view b, std::uint32_t begin, std::uint32_t end)
    {
        begin = std::max(begin, from);
        end = std::min(end, from + std::uint32_t(b.size()));

        if (ok && begin < end)
        {
            ok = mbedtls_md_update(&md, reinterpret_cast<const unsigned char*>(b.data()) + (begin - from),
                                   end - begin) == 0;
        }
    };

    // All of it but what signing itself changes.
    ok = ok && walk(file,
                    [&](std::uint32_t from, std::string_view b)
                    {
                        add(from, b, 0, at.checksum);
                        add(from, b, at.checksum + 4, at.entry);
                        add(from, b, at.entry + 8, at.table);
                    });
    std::string out(info ? mbedtls_md_get_size(info) : 0, '\0');
    ok = ok && mbedtls_md_finish(&md, reinterpret_cast<unsigned char*>(out.data())) == 0;
    mbedtls_md_free(&md);
    return ok ? out : std::string();
}

std::optional<Cms> Authenticode::strongest(const Cms& first)
{
    const auto strong = [](const Cms& c)
    {
        Der what(c.content());
        what.take(Der::kSequence);
        return c.type() == kIndirectData &&
               Cms::strong(what.in(Der::kSequence).in(Der::kSequence).take(Der::kOid)) != MBEDTLS_MD_NONE;
    };

    if (strong(first))
    {
        return first;
    }

    for (const std::string_view one : first.unsignedValues(kAnother))
    {
        if (const auto c = Cms::read(one); c && strong(*c))
        {
            return c;
        }
    }

    return std::nullopt;
}

std::string Authenticode::problem(const std::string& file, const std::string& subject)
{
    m_host.working("Checking who signed it");
    Layout at;
    std::string table;

    if (const std::string why = layout(file, &at, &table); !why.empty())
    {
        return why;
    }

    constexpr std::uint32_t kHeader = 8, kSignedData = 2;

    if (table.size() < kHeader || number(table, 6, 2) != kSignedData)
    {
        return "Its signature cannot be read";
    }

    Der all(std::string_view(table).substr(kHeader));
    const std::string_view outer = all.take(Der::kSequence);

    const std::size_t end = all.bad() ? 0 : std::size_t(outer.data() - table.data()) + outer.size();
    if (table.find_first_not_of('\0', end) != std::string::npos)
    {
        return "There is extra data after its signature";
    }

    const auto first = Cms::read(outer);

    if (!first)
    {
        return "Its signature cannot be read";
    }

    const auto best = strongest(*first);
    return best ? judge(*best, file, at, subject) : "Its signature is only SHA-1, which can be forged";
}

std::string Authenticode::judge(const Cms& cms, const std::string& file, const Layout& at, const std::string& subject)
{
    Der what(cms.content());
    const bool program = what.in(Der::kSequence).take(Der::kOid) == kProgram;
    Der hash = what.in(Der::kSequence);
    const mbedtls_md_type_t with = Cms::strong(hash.in(Der::kSequence).take(Der::kOid));
    const std::string_view wanted = hash.take(Der::kOctets);

    if (!program || hash.bad() || !cms.holds())
    {
        return "Its signature is not good";
    }

    const std::string found = digest(file, at, with);
    if (found.empty() || found != wanted)
    {
        return "The installer was changed after it was signed";
    }

    Authorities authorities(m_host, m_folder);

    if (!authorities.any())
    {
        return "Who signed it needs the list of authorities, roots.pem";
    }

    const Names names(cms.chain()[0]);
    mbedtls_x509_time now, then;

    if (mbedtls_x509_time_gmtime(Clock::now(nullptr), &now) != 0)
    {
        return "This computer has no clock";
    }

    const bool lasts = mbedtls_x509_crt_check_extended_key_usage(&names.certificate(), kOnlyWhileGood.data(),
                                                                 kOnlyWhileGood.size()) != 0;
    const mbedtls_x509_time when = lasts && stamped(cms, authorities, &then) ? then : now;
    if (const std::string why = authorities.problem(cms.chain(), oid(MBEDTLS_OID_CODE_SIGNING), when, true);
        !why.empty())
    {
        return "Its signature is not good: " + why;
    }

    const std::string name = names.common();

    if (!subject.empty() && (subject == name || subject == names.whole()))
    {
        return {};
    }

    return "It is signed by " + (name.empty() ? "somebody unknown" : name) + ", not by " + subject;
}

} // namespace updraft::legacy
