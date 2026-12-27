// +--------------------------------------------------------------------------------------------------+
// | File:        TextStore.h                                                                         |
// | Description: The machines' output, kept on disk in a private folder that goes away with this     |
// |              object, because 500 machines can print 500 MiB.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Sha256.h"
#include "updraft/results/Export.h"

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <string_view>

namespace updraft::results
{

// The machines' output, kept on disk in a private folder that goes away with this object, because 500 machines can
// print
// 500 MiB. Equal texts are kept once: a text is named by its SHA-256. "" names the empty text. Texts never change once
// written, so any thread may read them.
class UPDRAFT_RESULTS_EXPORT TextStore
{
public:
    static constexpr std::size_t kPiece = 64 * 1024;

    // One text being written, piece by piece.
    class UPDRAFT_RESULTS_EXPORT Writer
    {
    public:
        explicit Writer(TextStore& store);
        ~Writer();
        Writer(const Writer&) = delete;
        Writer& operator=(const Writer&) = delete;
        void add(std::string_view data);
        bool finish(std::string* key); // false when it could not be written
    private:
        TextStore& m_store;
        base::Sha256 m_hash;
        std::string m_file;
        std::ofstream m_out;
        std::int64_t m_size = 0;
    };

    bool isValid() const { return m_dir.isValid(); }

    std::int64_t size(const std::string& key) const;
    int count() const;
    // The text in pieces, until `piece` returns false; false when it could not be read to that point.
    bool read(const std::string& key, const std::function<bool(std::string_view piece)>& piece) const;
    // At most `max` bytes, cut at a whole character; *cut says whether there is more.
    std::string text(const std::string& key, std::size_t max, bool* cut = nullptr) const;
    // Whether it contains `needle`, ASCII letters of either case being equal.
    bool contains(const std::string& key, std::string_view needle) const;

private:
    std::string path(const std::string& key) const { return m_dir.path() + "/" + key; }

    base::ScratchDir m_dir;
    mutable std::mutex m_mutex;
    std::map<std::string, std::int64_t> m_sizes;
    int m_next = 0;
};

} // namespace updraft::results
