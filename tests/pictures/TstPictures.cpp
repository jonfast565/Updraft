// The icons of the software catalogue: made from a picture, a Mac's icon file or a Windows program, and what is
// refused.
#include "../fuzz/FuzzSupport.h"
#include "../packager/ProgramSamples.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/model/SoftwareIcon.h"
#include "updraft/packager/AppPicture.h"
#include "updraft/pictures/IconFiles.h"
#include "updraft/pictures/IconSheet.h"

#include <cstdint>
#include <filesystem>

using namespace updraft;
using packager::AppPicture;
using pictures::IconFiles;
using pictures::IconSheet;
using pictures::Picture;

class TstPictures
{
    static std::string n16(unsigned n) { return ProgramSamples::n16(std::uint16_t(n)); }

    static std::string n32(std::uint32_t n) { return ProgramSamples::n32(n); }

    static std::string big32(std::uint32_t n)
    {
        std::string text = n32(n);

        return { text[3], text[2], text[1], text[0] };
    }

    // Red on the left, green on the right, the lower half half see-through.
    static Picture sample(int side)
    {
        Picture picture(side, side);

        for (int y = 0; y < side; ++y)
        {
            for (int x = 0; x < side; ++x)
            {
                picture.set(x, y, x < side / 2 ? 255 : 0, x < side / 2 ? 0 : 255, 0, y < side / 2 ? 255 : 128);
            }
        }

        return picture;
    }

    // The same as icons of Windows hold it.
    static std::string bitmap(const Picture& p, unsigned bits, bool opacity = true)
    {
        std::string out = n32(40) + n32(std::uint32_t(p.width())) + n32(std::uint32_t(p.height() * 2)) + n16(1) +
                          n16(bits) + std::string(24, '\0');

        if (bits == 8)
        {
            for (unsigned i = 0; i < 256; ++i)
            {
                out +=
                    std::string{ char(0), char(i == 1 ? 255 : 0), char(i == 0 ? 255 : 0), char(0) }; // 0 red, 1 green
            }
        }

        for (int y = p.height() - 1; y >= 0; --y)
        {
            std::string row;

            for (int x = 0; x < p.width(); ++x)
            {
                if (bits == 8)
                {
                    row += char(p.at(x, y, 0) ? 0 : 1);
                    continue;
                }

                row += std::string{ char(p.at(x, y, 2)), char(p.at(x, y, 1)), char(p.at(x, y, 0)) };

                if (bits == 32)
                {
                    row += char(opacity ? p.at(x, y, 3) : 0);
                }
            }

            while (row.size() % 4)
            {
                row += '\0';
            }

            out += row;
        }

        for (int y = 0; y < p.height(); ++y)
        {
            // the upper half shows, the lower is masked out
            std::string row(std::size_t((p.width() + 31) / 32 * 4), y < p.height() / 2 ? '\xff' : '\0');

            out += row;
        }

        return out;
    }

    static std::string ico(const std::vector<std::string>& all)
    {
        std::string head = n16(0) + n16(1) + n16(unsigned(all.size()));
        std::string body;

        for (const std::string& one : all)
        {
            head += std::string(8, '\0') + n32(std::uint32_t(one.size())) +
                    n32(std::uint32_t(6 + 16 * all.size() + body.size()));
            body += one;
        }

        return head + body;
    }

    static std::string icns(const std::vector<std::string>& all)
    {
        std::string body;

        for (const std::string& one : all)
        {
            body += "ic07" + big32(std::uint32_t(one.size() + 8)) + one;
        }

        return "icns" + big32(std::uint32_t(body.size() + 8)) + body;
    }

public:
    void aPictureKeepsItsPixels()
    {
        const Picture picture = sample(64);
        std::string why;
        const auto back = Picture::fromPng(picture.toPng(), &why);

        REQUIRE_MESSAGE(back, why);
        CHECK(back->pixels() == picture.pixels());

        const Picture small = picture.square(16);

        CHECK_EQ(small.width(), 16);
        CHECK_EQ(int(small.at(0, 0, 0)), 255);
        CHECK_EQ(int(small.at(15, 0, 1)), 255);
        CHECK_EQ(int(small.at(15, 15, 3)), 128);

        Picture wide(40, 20);

        for (int y = 0; y < 20; ++y)
        {
            for (int x = 0; x < 40; ++x)
            {
                wide.set(x, y, 10, 20, 30, 255);
            }
        }

        const Picture square = wide.square(32); // in the middle, nothing above it

        CHECK_EQ(int(square.at(16, 0, 3)), 0);
        CHECK_EQ(int(square.at(16, 16, 2)), 30);

        // what can't be seen colours no edge
        Picture hidden(2, 2);

        hidden.set(0, 0, 200, 0, 0, 255);
        hidden.set(1, 0, 0, 0, 250, 0);
        CHECK_EQ(int(hidden.square(1).at(0, 0, 0)), 200);
        CHECK_EQ(int(hidden.square(1).at(0, 0, 2)), 0);
    }

    void twoFilesForEachIcon()
    {
        for (const int side : { 8, 20, 64, 1000 })
        {
            const IconFiles files = IconFiles::of(sample(side));

            CHECK_EQ(SoftwareIcon::problem(files.png, false), "");
            CHECK_EQ(SoftwareIcon::problem(files.plain, true), "");
            CHECK(SoftwareIcon::is(files.png, files.pngHash(), false));
            CHECK(!SoftwareIcon::is(files.png, files.plainHash(), false));
        }

        // noise can't be packed, so it gets smaller until it fits
        test::Random rng(7);
        Picture noise(256, 256);

        for (int y = 0; y < 256; ++y)
        {
            for (int x = 0; x < 256; ++x)
            {
                noise.set(x, y, std::uint8_t(rng.bounded(256u)), std::uint8_t(rng.bounded(256u)),
                          std::uint8_t(rng.bounded(256u)), 255);
            }
        }

        CHECK_EQ(SoftwareIcon::problem(IconFiles::of(noise).png, false), "");

        const std::string plain = IconFiles::of(sample(64)).plain;
        for (const int side : { SoftwareIcon::kLarge, SoftwareIcon::kSmall })
        {
            const auto left = SoftwareIcon::at(plain, side, 0, 0);
            const auto right = SoftwareIcon::at(plain, side, side - 1, side - 1);

            CHECK_EQ(int(left.red), 255);
            CHECK_EQ(int(right.green), 255);
            CHECK_EQ(int(right.opacity), 128);
            CHECK_EQ(int(SoftwareIcon::at(plain, side, side, 0).opacity), 0);
        }

        CHECK_EQ(int(SoftwareIcon::at("short", 32, 0, 0).opacity), 0);
    }

    void whatIsNoIcon()
    {
        const std::string good = sample(64).toPng();

        CHECK_EQ(SoftwareIcon::problem(good, false), "");
        CHECK(!SoftwareIcon::problem(sample(8).toPng(), false).empty());
        CHECK(!SoftwareIcon::problem(sample(600).toPng(), false).empty());
        CHECK(!SoftwareIcon::problem(Picture(64, 32).toPng(), false).empty());
        CHECK(!SoftwareIcon::problem(good.substr(0, good.size() - 1), false).empty());
        CHECK(!SoftwareIcon::problem("<svg/>", false).empty());
        CHECK(!SoftwareIcon::problem(std::string(SoftwareIcon::kPlainBytes + 1, 'x'), true).empty());

        const std::string hash(64, 'a');

        CHECK(SoftwareIcon::isPlace(hash + ".png"));
        CHECK(SoftwareIcon::isPlace(hash + ".raw"));

        for (const std::string& bad :
        {
            hash, hash + ".svg", "x" + hash + ".png", std::string("../a.png"), std::string(64, 'A') + ".png",
            std::string(64, 'g') + ".png"
        })
        {
            CHECK_MESSAGE(!SoftwareIcon::isPlace(bad), bad);
        }

        // a frame that promises more than anybody has memory for
        std::string huge = good;

        huge.replace(16, 8, std::string("\x7f\xff\xff\xff\x7f\xff\xff\xff", 8));
        CHECK(!Picture::fromPng(huge, nullptr));
    }

    void iconFiles()
    {
        std::string why;

        const std::string small = sample(16).toPng();
        const std::string large = sample(64).toPng();
        for (const std::string& file :
             { icns({ small, large }), ico({ small, large }), ico({ bitmap(sample(16), 32), bitmap(sample(64), 32) }) })
        {
            const auto largest = IconSheet::largest(file, &why);

            REQUIRE_MESSAGE(largest, why);
            CHECK_EQ(largest->width(), 64);
            CHECK(largest->pixels() == sample(64).pixels());
        }

        for (const std::string& one : { bitmap(sample(32), 24), bitmap(sample(32), 8), bitmap(sample(32), 32, false) })
        {
            // these show by their mask
            const auto windowsEntry = IconSheet::windowsEntry(one);

            REQUIRE(windowsEntry);
            CHECK_EQ(int(windowsEntry->at(0, 0, 0)), 255);
            CHECK_EQ(int(windowsEntry->at(31, 0, 1)), 255);
            CHECK_EQ(int(windowsEntry->at(0, 0, 3)), 255);
            CHECK_EQ(int(windowsEntry->at(0, 31, 3)), 0);
        }

        CHECK(!IconSheet::largest(icns({ "not a picture" }), &why));
        CHECK(!why.empty());
        CHECK(!IconSheet::largest("", &why));
    }

    void programsAndApplications()
    {
        test::TempDir dir;

        const auto keep = [&](const std::string& name, const std::string& bytes)
        {
            REQUIRE(base::Fs::writeFileAtomic(dir.path() + "/" + name, bytes));
            return dir.path() + "/" + name;
        };

        std::string why;

        for (const std::string& picture : { bitmap(sample(48), 32), sample(48).toPng() })
        {
            const auto otherPicture =
                AppPicture::of(keep("notes.exe", ProgramSamples::withIcon(picture, 48, 32)), &why);

            REQUIRE_MESSAGE(otherPicture, why);
            CHECK(otherPicture->pixels() == sample(48).pixels());
        }

        CHECK(!AppPicture::of(keep("plain.exe", ProgramSamples::windows(0x8664, 2, { "Acme", "1.0", "Acme" })), &why));
        CHECK(base::Text::contains(why, "no picture of its own"));
        CHECK(!AppPicture::of(keep("notes.txt", "hello"), &why));
        CHECK(!AppPicture::of(dir.path() + "/none.png", &why));
        CHECK(AppPicture::of(keep("one.png", sample(40).toPng()), &why));
        CHECK(IconFiles::ofFile(dir.path() + "/one.png", &why));
        CHECK(!IconFiles::ofFile(dir.path() + "/notes.txt", &why));

#ifdef __APPLE__
        const std::string app = dir.path() + "/Notes.app";

        REQUIRE(base::Fs::makeDirs(app + "/Contents/Resources"));
        REQUIRE(base::Fs::writeFileAtomic(app + "/Contents/Resources/Notes.icns", icns({ sample(128).toPng() })));

        const auto plist = [&](const std::string& icon)
        {
            REQUIRE(base::Fs::writeFileAtomic(
                app + "/Contents/Info.plist",
                "<?xml version=\"1.0\"?><plist version=\"1.0\"><dict><key>CFBundleIdentifier</key><string>org.example.notes</string><key>CFBundleIconFile</key><string>" +
                    icon + "</string></dict></plist>"));
        };

        for (const char* name : { "Notes", "Notes.icns" })
        {
            plist(name);

            const auto picture = AppPicture::of(app, &why);

            REQUIRE_MESSAGE(picture, why);
            CHECK_EQ(picture->width(), 128);
        }

        plist("../../../one");
        CHECK(!AppPicture::of(app, &why));

        // one as it comes with this system
        if (std::filesystem::exists("/System/Applications/TextEdit.app"))
        {
            const auto picture = AppPicture::of("/System/Applications/TextEdit.app", &why);

            REQUIRE_MESSAGE(picture, why);
            CHECK(picture->width() >= 128);
        }
#endif
    }

    void damagedFiles()
    {
        test::Random rng(0x1c0);

        const std::vector<std::string> samples =
        {
            icns({ sample(16).toPng() }), ico({ bitmap(sample(16), 32), bitmap(sample(16), 8), sample(16).toPng() }),
            ProgramSamples::withIcon(bitmap(sample(16), 24), 16, 24), sample(16).toPng()
        };

        for (const std::string& good : samples)
        {
            for (int i = 0; i < kTextIters; ++i)
            {
                const std::string bad = mutate(rng, good);

                for (const auto& p :
                {
                    IconSheet::largest(bad, nullptr), IconSheet::windowsEntry(bad), AppPicture::ofProgram(bad),
                    Picture::fromPng(bad, nullptr)
                })
                {
                    if (p)
                    {
                        REQUIRE(p->pixels().size() == std::size_t(p->width()) * std::size_t(p->height()) * 4);
                    }
                }

                SoftwareIcon::problem(bad, false);
            }
        }
    }
};

UPDRAFT_CASE(TstPictures, aPictureKeepsItsPixels)
UPDRAFT_CASE(TstPictures, twoFilesForEachIcon)
UPDRAFT_CASE(TstPictures, whatIsNoIcon)
UPDRAFT_CASE(TstPictures, iconFiles)
UPDRAFT_CASE(TstPictures, programsAndApplications)
UPDRAFT_CASE(TstPictures, damagedFiles)
