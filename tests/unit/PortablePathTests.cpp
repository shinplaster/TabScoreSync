// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/PortablePath.h"

#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace tss::core;

namespace
{

std::string toWin(const std::string& path, const std::string& home)
{
    return toPortablePath(path, home, PathStyle::Windows);
}

std::string toPosix(const std::string& path, const std::string& home)
{
    return toPortablePath(path, home, PathStyle::Posix);
}

std::string fromWin(const std::string& stored, const std::string& home)
{
    return expandPortablePath(stored, home, PathStyle::Windows);
}

std::string fromPosix(const std::string& stored, const std::string& home)
{
    return expandPortablePath(stored, home, PathStyle::Posix);
}

} // namespace

TEST_CASE("toPortablePath: Windows", "[state][portable]")
{
    const std::string home = "C:\\Users\\bob";
    CHECK(toWin("C:\\Users\\bob\\Music\\song.gp", home) == "~/Music/song.gp");
    CHECK(toWin("C:\\Users\\bob\\song.gp", home) == "~/song.gp");
    CHECK(toWin("C:\\Users\\bob\\Music\\song.gp", "C:\\Users\\bob\\") == "~/Music/song.gp"); // trailing separator
    CHECK(toWin("C:/Users/bob/Music/song.gp", home) == "~/Music/song.gp");                   // either separator

    // Case-insensitive on Windows.
    CHECK(toWin("c:\\users\\BOB\\Music\\song.gp", home) == "~/Music/song.gp");

    // Real segment boundary: bobby is not inside bob.
    CHECK(toWin("C:\\Users\\bobby\\song.gp", home) == "C:\\Users\\bobby\\song.gp");
    CHECK(toWin("C:\\Users\\bob.gp", home) == "C:\\Users\\bob.gp");

    // Outside the home, another drive, the home itself, an empty home: unchanged.
    CHECK(toWin("D:\\Music\\song.gp", home) == "D:\\Music\\song.gp");
    CHECK(toWin("C:\\Users\\bob", home) == "C:\\Users\\bob");
    CHECK(toWin("C:\\Users\\bob\\", home) == "C:\\Users\\bob\\");
    CHECK(toWin("C:\\Users\\bob\\Music\\song.gp", "") == "C:\\Users\\bob\\Music\\song.gp");

    // A remainder that is not an acceptable relative path stays absolute.
    CHECK(toWin("C:\\Users\\bob\\Music\\song.txt", home) == "C:\\Users\\bob\\Music\\song.txt");
    CHECK(toWin("C:\\Users\\bob\\CON\\song.gp", home) == "C:\\Users\\bob\\CON\\song.gp");
    CHECK(toWin("C:\\Users\\bob\\..\\song.gp", home) == "C:\\Users\\bob\\..\\song.gp");
    CHECK(toWin("C:\\Users\\bob\\\\song.gp", home) == "C:\\Users\\bob\\\\song.gp");

    // A drive-root home.
    CHECK(toWin("C:\\Music\\song.gp", "C:\\") == "~/Music/song.gp");

    // A UNC home.
    CHECK(toWin("\\\\server\\share\\bob\\a.gp", "\\\\server\\share\\bob") == "~/a.gp");
}

TEST_CASE("toPortablePath: POSIX", "[state][portable]")
{
    const std::string home = "/Users/bob";
    CHECK(toPosix("/Users/bob/Music/song.gp", home) == "~/Music/song.gp");
    CHECK(toPosix("/Users/bob/Music/song.gp", "/Users/bob/") == "~/Music/song.gp");
    CHECK(toPosix("/Users/bobby/song.gp", home) == "/Users/bobby/song.gp");
    CHECK(toPosix("/Users/Bob/song.gp", home) == "/Users/Bob/song.gp"); // case-sensitive
    CHECK(toPosix("/Volumes/Disk/song.gp", home) == "/Volumes/Disk/song.gp");
    CHECK(toPosix("/Users/bob/a.txt", home) == "/Users/bob/a.txt");

    // A home of "/" would swallow every path: not converted.
    CHECK(toPosix("/music/song.gp", "/") == "/music/song.gp");
    CHECK(toPosix("/music/song.gp", "") == "/music/song.gp");
}

TEST_CASE("expandPortablePath: Windows", "[state][portable]")
{
    const std::string home = "C:\\Users\\alice";
    CHECK(fromWin("~/Music/song.gp", home) == "C:\\Users\\alice\\Music\\song.gp");
    CHECK(fromWin("~/song.gp", "C:\\Users\\alice\\") == "C:\\Users\\alice\\song.gp");
    CHECK(fromWin("~/SONG.GP", home) == "C:\\Users\\alice\\SONG.GP");

    // Not a "~/" path: unchanged.
    CHECK(fromWin("C:\\Music\\song.gp", home) == "C:\\Music\\song.gp");
    CHECK(fromWin("~", home) == "~");
    CHECK(fromWin("~song.gp", home) == "~song.gp");
    CHECK(fromWin("~\\song.gp", home) == "~\\song.gp");
    CHECK(fromWin("", home) == "");

    // Invalid remainders stay as they are (a relative path, so checkRestorePath rejects them).
    for (const char* bad : {"~/../x.gp", "~/a/../x.gp", "~/./x.gp", "~/a//b.gp", "~//x.gp", "~/", "~/x.txt", "~/x",
                            "~/CON.gp", "~/a/NUL/x.gp", "~/COM1/x.gp", "~/a<b.gp", "~/a:b.gp", "~/a?.gp", "~/a./b.gp",
                            "~/a /b.gp", "~/.gp", "~/a/", "~/..."})
    {
        INFO(bad);
        CHECK(fromWin(bad, home) == bad);
    }
    CHECK(fromWin("~/x.gp", "") == "~/x.gp"); // no home: stays, then rejected

    // A UNC home gives a UNC path (the plugin then treats it as a Network path).
    CHECK(fromWin("~/a.gp", "\\\\server\\share\\alice") == "\\\\server\\share\\alice\\a.gp");
}

TEST_CASE("expandPortablePath: POSIX", "[state][portable]")
{
    const std::string home = "/home/alice";
    CHECK(fromPosix("~/Music/song.gp", home) == "/home/alice/Music/song.gp");
    CHECK(fromPosix("~/Music/song.gp", "/home/alice/") == "/home/alice/Music/song.gp");
    CHECK(fromPosix("~/song.gp", "/") == "/song.gp");
    CHECK(fromPosix("~/../x.gp", home) == "~/../x.gp");
    CHECK(fromPosix("~/a//b.gp", home) == "~/a//b.gp");
    CHECK(fromPosix("~/x.txt", home) == "~/x.txt");
    CHECK(fromPosix("/abs/song.gp", home) == "/abs/song.gp");
    // POSIX allows a device-like name and a backslash in a file name.
    CHECK(fromPosix("~/CON/x.gp", home) == "/home/alice/CON/x.gp");
}

TEST_CASE("toPortablePath and expandPortablePath round-trip", "[state][portable]")
{
    const std::string home = "C:\\Users\\bob";
    for (const char* path : {"C:\\Users\\bob\\Music\\song.gp", "C:\\Users\\bob\\a\\b\\c.GP",
                             "C:\\Users\\bob\\\xE6\x97\xA5\xE6\x9C\xAC\\x.gp"})
    {
        const auto portable = toWin(path, home);
        REQUIRE(portable.rfind("~/", 0) == 0);
        CHECK(fromWin(portable, home) == path);
    }
    const std::string posixHome = "/home/bob";
    const auto portable = toPosix("/home/bob/My Music/a.gp", posixHome);
    CHECK(portable == "~/My Music/a.gp");
    CHECK(fromPosix(portable, posixHome) == "/home/bob/My Music/a.gp");
}

TEST_CASE("isAcceptableRelativePath", "[state][portable]")
{
    CHECK(isAcceptableRelativePath("a.gp", PathStyle::Windows));
    CHECK(isAcceptableRelativePath("a/b c/d.GP", PathStyle::Windows));
    CHECK(isAcceptableRelativePath("a/b/c.gp", PathStyle::Posix));
    CHECK_FALSE(isAcceptableRelativePath("", PathStyle::Posix));
    CHECK_FALSE(isAcceptableRelativePath(".gp", PathStyle::Posix));
    CHECK_FALSE(isAcceptableRelativePath("a/../b.gp", PathStyle::Posix));
    CHECK_FALSE(isAcceptableRelativePath("a\x01.gp", PathStyle::Posix));
    CHECK_FALSE(isAcceptableRelativePath("a/b.gp/", PathStyle::Posix));
    CHECK(isAcceptableRelativePath("a:b.gp", PathStyle::Posix));
    CHECK_FALSE(isAcceptableRelativePath("a:b.gp", PathStyle::Windows));
}
