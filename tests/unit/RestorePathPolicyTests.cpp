// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/PluginStateBytes.h"
#include "core/state/PortablePath.h"
#include "core/state/RestorePathPolicy.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>

using namespace tss::core;

namespace
{

constexpr auto kLocal = RestorePathClass::Local;
constexpr auto kNetwork = RestorePathClass::Network;
constexpr auto kRejected = RestorePathClass::Rejected;

RestorePathClass win(std::string_view path)
{
    return classifyRestorePath(path, PathStyle::Windows);
}

RestorePathClass posix(std::string_view path)
{
    return classifyRestorePath(path, PathStyle::Posix);
}

} // namespace

TEST_CASE("Windows style: drive-absolute paths are local", "[state][path]")
{
    CHECK(win("C:\\Music\\song.gp") == kLocal);
    CHECK(win("c:/Music/song.gp") == kLocal);
    CHECK(win("Z:\\a.gp") == kLocal);
    CHECK(win("D:/Some Folder/\xE6\x97\xA5\xE6\x9C\xAC.gp") == kLocal); // UTF-8 file names are fine
    CHECK(win("C:\\Music\\SONG.GP") == kLocal);                         // extension is case-insensitive
    CHECK(win("C:\\Music\\song.Gp") == kLocal);
}

TEST_CASE("Windows style: UNC paths are network paths", "[state][path]")
{
    CHECK(win("\\\\server\\share\\song.gp") == kNetwork);
    CHECK(win("//server/share/song.gp") == kNetwork);
    CHECK(win("\\/server/share/song.gp") == kNetwork); // mixed separators are still UNC on Windows
    CHECK(win("/\\server\\share\\song.gp") == kNetwork);
    CHECK(win("\\\\192.168.0.5\\music\\song.gp") == kNetwork);
    CHECK(win("\\\\host.example.com@SSL\\DavWWWRoot\\song.gp") == kNetwork); // WebDAV form
}

TEST_CASE("Windows style: device and namespace paths are rejected", "[state][path]")
{
    CHECK(win("\\\\?\\C:\\Music\\song.gp") == kRejected);
    CHECK(win("\\\\?\\UNC\\server\\share\\song.gp") == kRejected);
    CHECK(win("\\\\.\\pipe\\evil.gp") == kRejected);
    CHECK(win("\\\\.\\C:\\song.gp") == kRejected);
    CHECK(win("//?/C:/song.gp") == kRejected);
    CHECK(win("//./pipe/evil.gp") == kRejected);
    CHECK(win("\\/?\\C:\\song.gp") == kRejected);
    CHECK(win("\\??\\C:\\song.gp") == kRejected); // NT namespace: a single leading backslash
}

TEST_CASE("Windows style: other malformed paths are rejected", "[state][path]")
{
    CHECK(win("") == kRejected);
    CHECK(win("C:song.gp") == kRejected); // drive-relative
    CHECK(win("C:Music\\song.gp") == kRejected);
    CHECK(win("\\foo\\song.gp") == kRejected); // root-relative
    CHECK(win("/foo/song.gp") == kRejected);
    CHECK(win("song.gp") == kRejected); // relative
    CHECK(win("..\\song.gp") == kRejected);
    CHECK(win("music\\song.gp") == kRejected);
    CHECK(win("\\\\\\server\\song.gp") == kRejected); // empty host
    CHECK(win("///server/song.gp") == kRejected);
    CHECK(win("\\\\") == kRejected);
    CHECK(win("1:\\song.gp") == kRejected);        // not a drive letter
    CHECK(win("C:\\a.gp:stream.gp") == kRejected); // alternate data stream
    CHECK(win("C:\\mu*sic\\song.gp") == kRejected);
    CHECK(win("C:\\mu?sic\\song.gp") == kRejected);
    CHECK(win("C:\\a<b>\\song.gp") == kRejected);
    CHECK(win("C:\\a|b\\song.gp") == kRejected);
}

TEST_CASE("Windows style: extension must be .gp after a non-empty name", "[state][path]")
{
    CHECK(win("C:\\Music\\song.gpx") == kRejected);
    CHECK(win("C:\\Music\\song.gp5") == kRejected);
    CHECK(win("C:\\Music\\song") == kRejected);
    CHECK(win("C:\\Music\\song.gp ") == kRejected);
    CHECK(win("C:\\Music\\.gp") == kRejected);     // no file name before the extension
    CHECK(win("C:\\Music.gp\\song") == kRejected); // the extension of a folder does not count
    CHECK(win("\\\\server\\share\\song.txt") == kRejected);
}

TEST_CASE("control characters and NUL are rejected in both styles", "[state][path]")
{
    CHECK(win(std::string_view("C:\\Music\\so\0ng.gp", 17)) == kRejected);
    CHECK(posix(std::string_view("/music/so\0ng.gp", 15)) == kRejected);
    CHECK(win("C:\\Music\\so\nng.gp") == kRejected);
    CHECK(win("C:\\Music\\so\rng.gp") == kRejected);
    CHECK(win("C:\\Music\\so\x01ng.gp") == kRejected);
    CHECK(win("C:\\Music\\so\x7Fng.gp") == kRejected);
    CHECK(posix("/music/so\tng.gp") == kRejected);
    CHECK(posix("/music/so\x1Fng.gp") == kRejected);
}

TEST_CASE("POSIX style", "[state][path]")
{
    CHECK(posix("/Users/me/Music/song.gp") == kLocal);
    CHECK(posix("/song.gp") == kLocal);
    CHECK(posix("/Users/me/Music/SONG.GP") == kLocal);
    CHECK(posix("/Users/me/a b/\xE6\x97\xA5.gp") == kLocal);
    CHECK(posix("/Users/me/a*b?c:d.gp") == kLocal); // legal characters on POSIX

    CHECK(posix("//server/share/song.gp") == kNetwork);
    CHECK(posix("//server/song.gp") == kNetwork);

    CHECK(posix("") == kRejected);
    CHECK(posix("song.gp") == kRejected);
    CHECK(posix("music/song.gp") == kRejected);
    CHECK(posix("./song.gp") == kRejected);
    CHECK(posix("~/song.gp") == kRejected);
    CHECK(posix("C:\\Music\\song.gp") == kRejected); // a Windows path is just a relative name here
    CHECK(posix("\\\\server\\share\\song.gp") == kRejected);
    CHECK(posix("//?/song.gp") == kRejected);
    CHECK(posix("//./song.gp") == kRejected);
    CHECK(posix("///song.gp") == kRejected);
    CHECK(posix("/music/song.gpx") == kRejected);
    CHECK(posix("/music/.gp") == kRejected);
}

TEST_CASE("the juce::String overload uses the native rules", "[state][path]")
{
    const auto native = nativePathStyle();
    CHECK(classifyRestorePath(juce::String("")) == kRejected);
    if (native == PathStyle::Windows)
    {
        CHECK(classifyRestorePath(juce::String("C:\\Music\\song.gp")) == kLocal);
        CHECK(classifyRestorePath(juce::String("\\\\server\\share\\song.gp")) == kNetwork);
    }
    else
    {
        CHECK(classifyRestorePath(juce::String("/Music/song.gp")) == kLocal);
        CHECK(classifyRestorePath(juce::String("//server/share/song.gp")) == kNetwork);
    }
}

TEST_CASE("classification never reads past a very long path", "[state][path]")
{
    const std::string longPath = "C:\\" + std::string(100000, 'a') + ".gp";
    CHECK(win(longPath) == kLocal);
    const std::string longBad = "C:\\" + std::string(100000, 'a') + ".txt";
    CHECK(win(longBad) == kRejected);
}

TEST_CASE("empty, dot and dot-dot segments are rejected (juce::File would rewrite them)", "[state][path]")
{
    // Probes that turned a "local" path into a UNC path or the working directory once juce::File
    // had collapsed them.
    CHECK(win("C:\\..\\\\\\server\\share\\x.gp") == kRejected);
    CHECK(win("C:/..///server/share/x.gp") == kRejected);
    CHECK(win("C:\\a\\..\\..\\\\\\server\\share\\x.gp") == kRejected);
    CHECK(win("C:\\..\\x.gp") == kRejected);
    CHECK(win("C:\\a\\..\\x.gp") == kRejected);
    CHECK(win("C:\\a\\.\\x.gp") == kRejected);
    CHECK(win("C:\\a\\\\x.gp") == kRejected); // consecutive separators
    CHECK(win("C:\\\\x.gp") == kRejected);
    CHECK(win("C:/a//x.gp") == kRejected);
    CHECK(win("C:\\a/\\x.gp") == kRejected);
    CHECK(win("C:\\a\\...\\x.gp") == kRejected); // Win32 strips trailing dots and spaces
    CHECK(win("C:\\a\\.. \\x.gp") == kRejected);
    CHECK(win("C:\\a\\. \\x.gp") == kRejected);
    CHECK(win("C:\\a\\ \\x.gp") == kRejected);
    CHECK(win("\\\\server\\share\\..\\x.gp") == kRejected);
    CHECK(win("\\\\server\\..\\x.gp") == kRejected);
    CHECK(win("\\\\..\\share\\x.gp") == kRejected);
    CHECK(win("\\\\server\\share\\.\\x.gp") == kRejected);
    CHECK(win("\\\\server\\share\\\\x.gp") == kRejected);
    CHECK(win("\\\\server\\\\share\\x.gp") == kRejected);

    CHECK(posix("/a/../x.gp") == kRejected);
    CHECK(posix("/../x.gp") == kRejected);
    CHECK(posix("/a/./x.gp") == kRejected);
    CHECK(posix("/a//x.gp") == kRejected);
    CHECK(posix("//server/share/../x.gp") == kRejected);
    CHECK(posix("//server//x.gp") == kRejected);

    // Names that merely contain dots are fine.
    CHECK(win("C:\\a.b\\..x\\x..gp") == kLocal);
    CHECK(win("C:\\.hidden\\x.gp") == kLocal);
    CHECK(posix("/a/...b/x.gp") == kLocal);
    CHECK(posix("/a/ /x.gp") == kLocal); // a space is a legal POSIX name
}

TEST_CASE("Windows segments ending in a dot or a space are rejected (Win32 strips them)", "[state][path]")
{
    CHECK(win("C:\\x.\\y.gp") == kRejected);
    CHECK(win("C:\\x \\y.gp") == kRejected);
    CHECK(win("C:\\a\\b..\\c.gp") == kRejected);
    CHECK(win("C:/x./y.gp") == kRejected);
    CHECK(win("\\\\server\\share.\\y.gp") == kRejected);
    CHECK(win("\\\\server\\share\\x \\y.gp") == kRejected);
    CHECK(win("C:\\y.gp.") == kRejected);
    CHECK(win("C:\\y.gp ") == kRejected);

    // Positive controls: dots and spaces inside a name are fine.
    CHECK(win("C:\\x.y\\z.gp") == kLocal);
    CHECK(win("C:\\.hidden\\z.gp") == kLocal);
    CHECK(win("C:\\x y\\z.gp") == kLocal);
    CHECK(win("\\\\server\\share\\x.y\\z.gp") == kNetwork);

    // POSIX is unchanged: trailing dots and spaces are legal names there.
    CHECK(posix("/x./y.gp") == kLocal);
    CHECK(posix("/x /y.gp") == kLocal);
}

TEST_CASE("Windows reserved device names are rejected in any segment", "[state][path]")
{
    for (const char* name : {"CON", "con", "Con", "PRN", "AUX", "NUL", "nUl", "COM0", "COM1", "com9", "LPT0", "LPT1",
                             "lpt9", "CONIN$", "conout$"})
    {
        CAPTURE(name);
        const std::string n = name;
        CHECK(win("C:\\" + n + ".gp") == kRejected);    // last segment
        CHECK(win("C:\\" + n + "\\x.gp") == kRejected); // folder
        CHECK(win("C:\\a\\" + n + "\\b\\x.gp") == kRejected);
        CHECK(win("C:\\a\\" + n + ".txt\\x.gp") == kRejected); // everything after the first dot is ignored
        CHECK(win("C:\\a\\" + n + " .x\\y.gp") == kRejected);  // trailing spaces are ignored
        CHECK(win("C:\\a\\" + n + "..gp") == kRejected);
        CHECK(win("\\\\server\\share\\" + n + "\\x.gp") == kRejected);
    }

    // Superscript digits (U+00B9, U+00B2, U+00B3) are device names as well.
    for (const char* name : {"COM\xC2\xB9", "COM\xC2\xB2", "COM\xC2\xB3", "LPT\xC2\xB9", "lpt\xC2\xB2", "LPT\xC2\xB3"})
    {
        CAPTURE(name);
        CHECK(win("C:\\" + std::string(name) + ".gp") == kRejected);
        CHECK(win("C:\\a\\" + std::string(name) + "\\x.gp") == kRejected);
    }

    // Similar names are fine.
    CHECK(win("C:\\CONSOLE\\x.gp") == kLocal);
    CHECK(win("C:\\COM10\\x.gp") == kLocal);
    CHECK(win("C:\\COM\\x.gp") == kLocal);
    CHECK(win("C:\\LPT\\x.gp") == kLocal);
    CHECK(win("C:\\ACON\\x.gp") == kLocal);
    CHECK(win("C:\\CONIN\\x.gp") == kLocal);
    CHECK(win("C:\\COM\xC2\xB4\\x.gp") == kLocal); // U+00B4 is not a superscript digit
    CHECK(win("C:\\xCON.gp") == kLocal);

    // On POSIX these are ordinary names.
    CHECK(posix("/CON/NUL/x.gp") == kLocal);
    CHECK(posix("/a/COM1.gp") == kLocal);
}

TEST_CASE("POSIX automount trees are network paths", "[state][path]")
{
    CHECK(posix("/net/host/export/x.gp") == kNetwork);
    CHECK(posix("/Network/Servers/host/x.gp") == kNetwork);
    CHECK(posix("/NET/host/x.gp") == kNetwork); // case-insensitive file systems
    CHECK(posix("/network/x.gp") == kNetwork);
    CHECK(posix("/net/x.gp") == kNetwork);

    CHECK(posix("/Volumes/Disk/x.gp") == kLocal); // ordinary local disks
    CHECK(posix("/netx/x.gp") == kLocal);         // only the exact top-level names
    CHECK(posix("/networks/x.gp") == kLocal);
    CHECK(posix("/home/net/x.gp") == kLocal);
    CHECK(posix("/mnt/net/x.gp") == kLocal);
    CHECK(posix("/net.gp") == kLocal); // a file called net.gp, not the directory
    CHECK(posix("/net/../etc/x.gp") == kRejected);
}

TEST_CASE("the double check agrees with the raw classifier on plain paths", "[state][path]")
{
    // These are no-ops for juce::File apart from the separator style.
    if (nativePathStyle() == PathStyle::Windows)
    {
        const auto local = checkRestorePath("C:/Music/song.gp");
        CHECK(local.pathClass == kLocal);
        CHECK(local.path == "C:\\Music\\song.gp"); // the path to open and show
        CHECK(checkRestorePath("C:\\Music\\song.gp").path == "C:\\Music\\song.gp");

        const auto network = checkRestorePath("//server/share/song.gp");
        CHECK(network.pathClass == kNetwork);
        CHECK(network.path == "\\\\server\\share\\song.gp");
    }
    else
    {
        const auto local = checkRestorePath("/Users/me/song.gp");
        CHECK(local.pathClass == kLocal);
        CHECK(local.path == "/Users/me/song.gp");
        const auto network = checkRestorePath("//server/share/song.gp");
        CHECK(network.pathClass == kNetwork);
        CHECK(network.path == "//server/share/song.gp");
        CHECK(checkRestorePath("/net/host/song.gp").pathClass == kNetwork);
    }

    CHECK(checkRestorePath("").pathClass == kRejected);
    CHECK(checkRestorePath("").path.isEmpty());
}

TEST_CASE("the double check rejects the juce::File normalisation probes", "[state][path]")
{
    // juce::File would turn each of these into a UNC path or into a path below the working
    // directory; the end-to-end check must refuse them all and hand out no path.
    const char* probes[] = {
        "C:\\..\\\\\\server\\share\\x.gp",
        "C:/..///server/share/x.gp",
        "C:\\a\\..\\..\\\\\\server\\share\\x.gp",
        "C:\\..\\x.gp",
        "/../x.gp",
        "/a/../../net/host/x.gp",
        "//server/../x.gp",
    };
    for (const char* probe : probes)
    {
        CAPTURE(probe);
        const auto checked = checkRestorePath(probe);
        CHECK(checked.pathClass == kRejected);
        CHECK(checked.path.isEmpty());
    }
}

TEST_CASE("the double check refuses a normalisation that disagrees with the raw text", "[state][path]")
{
    const auto windowsStyle = PathStyle::Windows;
    const auto posixStyle = PathStyle::Posix;

    // Agreement: only the separator style may change.
    CHECK(checkNormalisedRestorePath("C:/a/x.gp", "C:\\a\\x.gp", windowsStyle).pathClass == kLocal);
    CHECK(checkNormalisedRestorePath("C:/a/x.gp", "C:\\a\\x.gp", windowsStyle).path == "C:\\a\\x.gp");
    CHECK(checkNormalisedRestorePath("/a/x.gp", "/a/x.gp", posixStyle).pathClass == kLocal);

    // The raw text is Local but the normaliser produced a UNC path (the original probe).
    CHECK(checkNormalisedRestorePath("C:\\a\\x.gp", "\\\\server\\share\\x.gp", windowsStyle).pathClass == kRejected);
    CHECK(checkNormalisedRestorePath("C:\\a\\x.gp", "\\\\server\\share\\x.gp", windowsStyle).path.isEmpty());
    // Network turned Local, Local turned Network, either turned invalid.
    CHECK(checkNormalisedRestorePath("//server/share/x.gp", "C:\\x.gp", windowsStyle).pathClass == kRejected);
    CHECK(checkNormalisedRestorePath("/a/x.gp", "//a/x.gp", posixStyle).pathClass == kRejected);
    CHECK(checkNormalisedRestorePath("C:\\a\\x.gp", "x.gp", windowsStyle).pathClass == kRejected);
    CHECK(checkNormalisedRestorePath("C:\\a\\x.gp", "C:\\a\\..\\x.gp", windowsStyle).pathClass == kRejected);
    // Same class but another file: still refused (the opened path must be the shown path).
    CHECK(checkNormalisedRestorePath("C:\\a\\x.gp", "C:\\b\\x.gp", windowsStyle).pathClass == kRejected);
    CHECK(checkNormalisedRestorePath("/a/x.gp", "/net/x.gp", posixStyle).pathClass == kRejected);
    // A rejected raw path stays rejected whatever the normaliser says.
    CHECK(checkNormalisedRestorePath("C:\\..\\x.gp", "C:\\x.gp", windowsStyle).pathClass == kRejected);
}

TEST_CASE("statePathNamesFile compares a saved path with a file", "[state][path]")
{
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("tss_names_file.gp");
    const auto full = file.getFullPathName();

    CHECK(statePathNamesFile(full, file));
    CHECK_FALSE(statePathNamesFile(full, file.getSiblingFile("other.gp")));
    CHECK_FALSE(statePathNamesFile({}, file));
    CHECK_FALSE(statePathNamesFile("relative/x.gp", juce::File()));
    CHECK_FALSE(statePathNamesFile("not a path", file));
    CHECK_FALSE(statePathNamesFile(full + "x", file)); // another file name

    // Another spelling of the same path: forward slashes name the same file (juce::File makes them the same).
    CHECK(statePathNamesFile(full.replaceCharacter('\\', '/'), file));
    // A path that is refused names nothing, even if it looks like the file.
    CHECK_FALSE(statePathNamesFile(full.replace("tss_names_file.gp", "..\\tss_names_file.gp"), file));
    if (!juce::File::areFileNamesCaseSensitive())
        CHECK(statePathNamesFile(full.toUpperCase(), file));
}

// ------------------------------------------------------------------------------------------------
// persistedRestorePath (rule A: the saved path never depends on what is at the path)
// ------------------------------------------------------------------------------------------------


namespace
{

constexpr juce::juce_wchar kBackslash = 0x5C;

/** Platform separators from '/'-separated text (a backslash is written as a char code to keep the source simple). */
std::string nativeSeparators(std::string text)
{
#if JUCE_WINDOWS
    for (auto& c : text)
        if (c == '/')
            c = static_cast<char>(0x5C);
#endif
    return text;
}

juce::String persisted(const std::string& text)
{
    return persistedRestorePath(juce::String::fromUTF8(text.c_str()));
}

} // namespace

TEST_CASE("persistedRestorePath: the normalised path, whatever the file", "[state][path][persist]")
{
#if JUCE_WINDOWS
    // '/' separators become '\', for a local path, a path of another user (not converted to "~/"), and a UNC path.
    CHECK(persisted("D:/Scores/secret.gp").toStdString() == nativeSeparators("D:/Scores/secret.gp"));
    CHECK(persisted("C:/Users/some-wrong-guess/Music/a.gp").toStdString() ==
          nativeSeparators("C:/Users/some-wrong-guess/Music/a.gp"));
    CHECK(persisted("//server/share/x.gp").toStdString() == nativeSeparators("//server/share/x.gp"));
    // A "~/" path: expanded with the home folder first (PortablePath), then normalised.
    const auto expanded = expandPortablePath(juce::String("~/Music/a.gp"), juce::String("C:/Users/alice"));
    CHECK(persisted(expanded.toStdString()).toStdString() == nativeSeparators("C:/Users/alice/Music/a.gp"));
#else
    CHECK(persisted("/home/x/Music/a.gp").toStdString() == "/home/x/Music/a.gp");
    const auto expanded = expandPortablePath(juce::String("~/Music/a.gp"), juce::String("/home/alice"));
    CHECK(persisted(expanded.toStdString()).toStdString() == "/home/alice/Music/a.gp");
#endif

    // It is exactly what the policy check says, and a second application changes nothing.
    for (const char* raw : {"D:/Scores/secret.gp", "C:/Users/x/a.gp", "//server/share/x.gp", "/home/x/a.gp", "/a/b.gp"})
    {
        const auto text = juce::String(raw);
        const auto checked = checkRestorePath(text);
        if (checked.pathClass == RestorePathClass::Rejected)
        {
            CHECK(persistedRestorePath(text).isEmpty());
        }
        else
        {
            CHECK(persistedRestorePath(text) == checked.path);
            CHECK(persistedRestorePath(persistedRestorePath(text)) == persistedRestorePath(text));
        }
    }

    // Rejected and empty paths persist as nothing.
    CHECK(persisted("").isEmpty());
    CHECK(persisted("relative/x.gp").isEmpty());
    CHECK(persisted("~/../x.gp").isEmpty());
    CHECK(persisted("/not-a-score.txt").isEmpty());
}

TEST_CASE("persistedRestorePath: the saved bytes are the same whether the file exists or not", "[state][path][persist]")
{
    // The state that the plugin keeps after a restore is built from the persisted path alone: a path that names a file
    // that exists (the fixture, spelled with '/') and one that does not give the same bytes except for the path text,
    // and each path gives the same bytes every time.
    const auto existing = juce::File(juce::String::fromUTF8(TSS_FIXTURES_DIR)).getChildFile("simple_44.gp");
    const auto existingSlashes = existing.getFullPathName().replaceCharacter(kBackslash, '/');
    const auto missing = existing.getParentDirectory().getChildFile("does-not-exist-xyz.gp").getFullPathName().replaceCharacter(kBackslash, '/');

    const auto serialisedFor = [](const juce::String& raw)
    {
        PluginState state;
        state.filePath = persistedRestorePath(raw);
        const auto bytes = serializeState(state);
        REQUIRE(bytes.has_value());
        return std::string(static_cast<const char*>(bytes->getData()), bytes->getSize());
    };

    const auto a = serialisedFor(existingSlashes);
    const auto b = serialisedFor(missing);
    CHECK(a == serialisedFor(existingSlashes));
    CHECK(b == serialisedFor(missing));
    // Same shape: the two differ only in the path text, so nothing else tells whether the file was there.
    CHECK(a.size() - existingSlashes.length() == b.size() - missing.length());
}
