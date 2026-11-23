// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "TestSupport.h"

#include "core/gpif/PartConfiguration.h"
#include "core/layout/NotationDefaults.h"
#include "core/layout/StaffSlots.h"
#include "core/state/NotationOverrides.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

using namespace tss::core;

namespace
{

using Bytes = std::vector<std::uint8_t>;

std::optional<std::uint8_t> flagsOf(unsigned value)
{
    return static_cast<std::uint8_t>(value);
}

void putInt(Bytes& out, std::uint32_t value)
{
    for (int shift = 24; shift >= 0; shift -= 8)
        out.push_back(static_cast<std::uint8_t>(value >> shift));
}

/** One view per entry of `views` (isMultiRail 0). */
Bytes makeConfig(const std::vector<std::vector<std::uint8_t>>& views)
{
    Bytes out;
    putInt(out, static_cast<std::uint32_t>(views.size()));
    for (const auto& flags : views)
    {
        out.push_back(0);
        putInt(out, static_cast<std::uint32_t>(flags.size()));
        out.insert(out.end(), flags.begin(), flags.end());
    }
    return out;
}

std::optional<PartConfigurationViews> parse(const Bytes& bytes)
{
    return parsePartConfiguration(bytes.data(), bytes.size());
}

} // namespace

TEST_CASE("PartConfiguration parses the layout of a real file", "[partconfig]")
{
    const auto views = parse(makeConfig({{3, 3}, {3}, {3}}));
    REQUIRE(views.has_value());
    REQUIRE(views->size() == 3);
    CHECK((*views)[0] == std::vector<std::uint8_t>{3, 3});
    CHECK((*views)[2] == std::vector<std::uint8_t>{3});
}

TEST_CASE("PartConfiguration rejects malformed data without crashing", "[partconfig]")
{
    CHECK_FALSE(parsePartConfiguration(nullptr, 10).has_value());
    CHECK_FALSE(parse({}).has_value());
    CHECK_FALSE(parse({0, 0}).has_value());

    // Zero views is valid but gives no flags.
    const auto none = parse(makeConfig({}));
    REQUIRE(none.has_value());
    CHECK(none->empty());

    // Truncated at every length.
    const auto good = makeConfig({{3, 3}, {3}, {3}});
    for (std::size_t n = 0; n + 1 < good.size(); ++n)
    {
        const Bytes cut(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(n));
        std::string problem;
        // Must never read out of range (sanitizers and page heap catch it); the result is not checked here.
        (void) parsePartConfiguration(cut.data(), cut.size(), &problem);
    }
    {
        const Bytes cut(good.begin(), good.end() - 1);
        std::string problem;
        CHECK_FALSE(parsePartConfiguration(cut.data(), cut.size(), &problem).has_value());
        CHECK_FALSE(problem.empty());
    }

    // Huge counts.
    Bytes hugeViews;
    putInt(hugeViews, 0x7fffffff);
    hugeViews.push_back(0);
    CHECK_FALSE(parse(hugeViews).has_value());
    Bytes negativeViews;
    putInt(negativeViews, 0xffffffffu);
    CHECK_FALSE(parse(negativeViews).has_value());

    Bytes hugeTracks;
    putInt(hugeTracks, 1);
    hugeTracks.push_back(0);
    putInt(hugeTracks, 0x7fffffff);
    hugeTracks.push_back(3);
    CHECK_FALSE(parse(hugeTracks).has_value());

    // Larger than the cap.
    const Bytes big(kMaxPartConfigurationBytes + 1, 0);
    CHECK_FALSE(parse(big).has_value());
}

TEST_CASE("partFlagsForTrack prefers the single-track view", "[partconfig]")
{
    const PartConfigurationViews views{{0x01, 0x02}, {0x02}, {}};
    CHECK(partFlagsForTrack(views, 0) == flagsOf(0x02)); // view 1
    CHECK(partFlagsForTrack(views, 1) == flagsOf(0x02)); // view 2 is empty: view 0 entry 1
    CHECK_FALSE(partFlagsForTrack(views, 2).has_value());
    CHECK_FALSE(partFlagsForTrack({}, 0).has_value());
}

TEST_CASE("notation default follows the flags", "[partconfig]")
{
    CHECK(notationFromPartFlags(flagsOf(0x01)) == NotationMode::Standard);
    CHECK(notationFromPartFlags(flagsOf(0x02)) == NotationMode::Tab);
    CHECK(notationFromPartFlags(flagsOf(0x03)) == NotationMode::Both);
    CHECK(notationFromPartFlags(flagsOf(0x0f)) == NotationMode::Both);
    CHECK(notationFromPartFlags(flagsOf(0x04)) == NotationMode::Both); // slash only: neither staff nor tab
    CHECK(notationFromPartFlags(flagsOf(0x00)) == NotationMode::Both);
    CHECK(notationFromPartFlags(flagsOf(0x0a)) == NotationMode::Tab);
    CHECK(notationFromPartFlags(std::nullopt) == NotationMode::Both);
}

TEST_CASE("the notation follows the two toggles", "[partconfig]")
{
    CHECK(notationFromToggles(true, true) == std::optional<NotationMode>(NotationMode::Both));
    CHECK(notationFromToggles(true, false) == std::optional<NotationMode>(NotationMode::Tab));
    CHECK(notationFromToggles(false, true) == std::optional<NotationMode>(NotationMode::Standard));
    CHECK_FALSE(notationFromToggles(false, false).has_value());
    for (const auto mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
        CHECK(notationFromToggles(tabToggleOn(mode), standardToggleOn(mode)) == std::optional<NotationMode>(mode));
}

TEST_CASE("the fixtures carry their PartConfiguration", "[partconfig]")
{
    const auto staff = tss::test::loadFixture("staff");
    REQUIRE(staff.ok());
    REQUIRE(staff.score->tracks.size() == 2);
    for (const auto& track : staff.score->tracks)
    {
        CHECK(track.partFlags == flagsOf(0x03));
        CHECK(defaultNotationFor(track) == NotationMode::Both);
    }

    const auto notation = tss::test::loadFixture("notation");
    REQUIRE(notation.ok());
    REQUIRE_FALSE(notation.score->tracks.empty());
    CHECK(notation.score->tracks[0].partFlags == flagsOf(0x02));
    CHECK(defaultNotationFor(notation.score->tracks[0]) == NotationMode::Tab);

    // A file without the entry gives no flags and no warning about it.
    const auto simple = tss::test::loadFixture("simple_44");
    REQUIRE(simple.ok());
    if (!simple.score->tracks.empty() && !simple.score->tracks[0].partFlags)
        CHECK(defaultNotationFor(simple.score->tracks[0]) == NotationMode::Both);
}

TEST_CASE("a PartConfiguration entry above the size limit only costs a warning", "[partconfig]")
{
    const auto xml = tss::test::fixtureXml("simple_44");
    REQUIRE_FALSE(xml.empty());
    const auto zip = tss::test::makeZip(
        {{"Content/score.gpif", xml}, {"Content/PartConfiguration", std::string(kMaxPartConfigurationBytes + 1, 'x')}});
    const auto result = loadScore(zip.getData(), zip.getSize());
    REQUIRE(result.ok());
    CHECK_FALSE(result.score->tracks[0].partFlags.has_value());
    bool warned = false;
    for (const auto& line : result.warnings)
        warned = warned || line.find("PartConfiguration is too large") != std::string::npos;
    CHECK(warned);
}

TEST_CASE("a damaged PartConfiguration entry only costs a warning", "[partconfig]")
{
    const auto xml = tss::test::fixtureXml("simple_44");
    REQUIRE_FALSE(xml.empty());

    const auto zip = tss::test::makeZip({{"Content/score.gpif", xml}, {"Content/PartConfiguration", std::string(3, '\0')}});
    const auto result = loadScore(zip.getData(), zip.getSize());
    REQUIRE(result.ok());
    CHECK_FALSE(result.score->tracks[0].partFlags.has_value());
    bool warned = false;
    for (const auto& line : result.warnings)
        warned = warned || line.find("PartConfiguration") != std::string::npos;
    CHECK(warned);

    // A valid entry with fewer views than tracks leaves the rest unset.
    const std::string valid(reinterpret_cast<const char*>(makeConfig({{1}}).data()), makeConfig({{1}}).size());
    const auto zip2 = tss::test::makeZip({{"Content/score.gpif", xml}, {"Content/PartConfiguration", valid}});
    const auto result2 = loadScore(zip2.getData(), zip2.getSize());
    REQUIRE(result2.ok());
    CHECK(result2.score->tracks[0].partFlags == flagsOf(0x01));
}

TEST_CASE("notation overrides are found by index and name", "[partconfig][state]")
{
    ScoreModel score;
    for (const char* name : {"Lead", "Rhythm", "Bass"})
    {
        Track track;
        track.name = name;
        track.tuningMidi = {64, 59, 55, 50, 45, 40};
        track.staves.resize(1); // (a track with a staff: one that the layout can draw)
        score.tracks.push_back(track);
    }
    const NotationMode fileDefault = NotationMode::Both;

    std::vector<NotationOverride> list;
    list = withNotationOverride(score, list, 1, NotationMode::Tab, fileDefault);
    REQUIRE(list.size() == 1);
    CHECK(list[0].trackName == "Rhythm");
    CHECK(effectiveNotation(score, list, 1) == NotationMode::Tab);
    CHECK(effectiveNotation(score, list, 0) == NotationMode::Both);

    // Changing it again replaces; choosing the default removes.
    list = withNotationOverride(score, list, 1, NotationMode::Standard, fileDefault);
    REQUIRE(list.size() == 1);
    CHECK(effectiveNotation(score, list, 1) == NotationMode::Standard);
    list = withNotationOverride(score, list, 1, fileDefault, fileDefault);
    CHECK(list.empty());

    // A track moved to another index is found by its name.
    list = {{1, "Rhythm", NotationMode::Tab}};
    ScoreModel shifted;
    shifted.tracks = {score.tracks[1], score.tracks[0], score.tracks[2]};
    CHECK(effectiveNotation(shifted, list, 0) == NotationMode::Tab);
    CHECK_FALSE(findNotationOverride(shifted, list, 1).has_value()); // index 1 is "Lead" now

    // An entry that still names its own track by index and name does not leak to a track with the same name.
    ScoreModel twins;
    Track a;
    a.name = "Gtr";
    a.tuningMidi = {64};
    twins.tracks = {a, a};
    list = {{1, "Gtr", NotationMode::Standard}};
    CHECK_FALSE(findNotationOverride(twins, list, 0).has_value());
    CHECK(findNotationOverride(twins, list, 1) == std::optional<NotationMode>(NotationMode::Standard));

    // A drum kit (no strings) is only ever drawn as before; bad indices change nothing.
    Track drums;
    drums.name = "Drums";
    score.tracks.push_back(drums);
    CHECK(effectiveNotation(score, {}, 3) == NotationMode::Tab);
    CHECK(withNotationOverride(score, {}, 9, NotationMode::Tab, fileDefault).empty());

    // The list is bounded.
    std::vector<NotationOverride> many;
    for (std::size_t i = 0; i < kMaxNotationOverrides; ++i)
        many.push_back({0, "x", NotationMode::Tab});
    many = withNotationOverride(score, many, 2, NotationMode::Tab, fileDefault);
    CHECK(many.size() == kMaxNotationOverrides);
}

TEST_CASE("the oldest notation override is dropped at the cap", "[partconfig][state]")
{
    ScoreModel score;
    Track track;
    track.name = "T";
    track.tuningMidi = {64, 59, 55, 50, 45, 40};
    track.staves.resize(1);
    score.tracks = {track, track, track};
    std::vector<NotationOverride> many;
    for (std::size_t i = 0; i < kMaxNotationOverrides; ++i)
        many.push_back({1000 + static_cast<int>(i), "other", NotationMode::Tab}); // none of them names a track here
    many = withNotationOverride(score, many, 2, NotationMode::Tab, NotationMode::Both);
    REQUIRE(many.size() == kMaxNotationOverrides);
    CHECK(many.front().trackIndex == 1001); // the oldest (1000) is gone
    CHECK(many.back().trackIndex == 2);
    CHECK(effectiveNotation(score, many, 2) == NotationMode::Tab);
    // Replacing an entry that is there does not evict anything.
    many = withNotationOverride(score, many, 2, NotationMode::Standard, NotationMode::Both);
    CHECK(many.size() == kMaxNotationOverrides);
    CHECK(many.front().trackIndex == 1001);
    CHECK(effectiveNotation(score, many, 2) == NotationMode::Standard);
}

TEST_CASE("every duplicate override of a track goes when the choice changes", "[partconfig][state]")
{
    ScoreModel score;
    for (const char* name : {"Lead", "Rhythm"})
    {
        Track track;
        track.name = name;
        track.tuningMidi = {64, 59, 55, 50, 45, 40};
        track.staves.resize(1); // (a track with a staff: one that the layout can draw)
        score.tracks.push_back(track);
    }
    const NotationMode fileDefault = NotationMode::Both;
    const std::vector<NotationOverride> hostile = {{1, "Rhythm", NotationMode::Tab},
                                                   {0, "Lead", NotationMode::Standard},
                                                   {1, "Rhythm", NotationMode::Standard},
                                                   {7, "Rhythm", NotationMode::Tab}}; // by name only

    auto list = withNotationOverride(score, hostile, 1, fileDefault, fileDefault);
    CHECK_FALSE(findNotationOverride(score, list, 1).has_value());
    CHECK(effectiveNotation(score, list, 1) == fileDefault);
    CHECK(effectiveNotation(score, list, 0) == NotationMode::Standard); // the other track is untouched
    CHECK(list.size() == 1);

    list = withNotationOverride(score, hostile, 1, NotationMode::Tab, fileDefault);
    CHECK(effectiveNotation(score, list, 1) == NotationMode::Tab);
    CHECK(list.size() == 2);
}

// ---- Phase 6b: the notation of several shown tracks ----

namespace
{

/**
 * 0 "Lead" (tab-capable, file default Both), 1 "Bass" (tab-capable, default Both), 2 "Piano" (no strings), 3 "Drums".
 */
ScoreModel makeBand()
{
    ScoreModel score;
    for (const char* name : {"Lead", "Bass"})
    {
        Track track;
        track.name = name;
        track.tuningMidi = {64, 59, 55, 50, 45, 40};
        track.staves.resize(1);
        score.tracks.push_back(track);
    }
    Track piano;
    piano.name = "Piano";
    piano.tabCapable = false;
    piano.staves.resize(2);
    score.tracks.push_back(piano);
    Track drums;
    drums.name = "Drums";
    drums.instrument = InstrumentKind::Drums;
    score.tracks.push_back(drums);
    return score;
}

} // namespace

TEST_CASE("trackViewsFor gives each track its effective notation, canonical for the cache key", "[partconfig][shown]")
{
    const auto score = makeBand();
    const std::vector<NotationOverride> overrides{{1, "Bass", NotationMode::Tab}, {2, "Piano", NotationMode::Tab}};

    const TrackViewList views = trackViewsFor(score, {0, 1, 2}, overrides);
    REQUIRE(views.size() == 3);
    CHECK(views.items[0] == TrackView{0, NotationMode::Both}); // the file default
    CHECK(views.items[1] == TrackView{1, NotationMode::Tab});  // the override
    CHECK(views.items[2] == TrackView{2, NotationMode::Standard}); // a piano is Standard whatever the override says

    // The list is what normalizedTrackViews() would make of it: the engine's own normalization changes nothing.
    LayoutSettings settings;
    settings.tracks = views;
    const auto normalized = normalizedTrackViews(score, settings);
    REQUIRE(normalized.size() == views.size());
    for (std::size_t i = 0; i < normalized.size(); ++i)
        CHECK(normalized[i] == views.items[i]);

    // Equal choices are equal requests, however the overrides came about.
    LayoutSettings other;
    other.tracks = trackViewsFor(score, {0, 1, 2}, {{1, "Bass", NotationMode::Tab}});
    CHECK(settings.normalized() == other.normalized());

    // No more than kMaxShownTracks.
    std::vector<int> many(kMaxShownTracks + 3, 0);
    CHECK(trackViewsFor(score, many, {}).size() == kMaxShownTracks);
}

TEST_CASE("shownNotation: what the toolbar toggles show for the shown tracks", "[partconfig][shown]")
{
    const auto score = makeBand();

    SECTION("one track that can show tablature: its notation")
    {
        const auto shown = shownNotation(score, {{0, "Lead", NotationMode::Tab}}, {0});
        CHECK(shown == ShownNotation{NotationMode::Tab, true, false});
    }
    SECTION("tracks that agree")
    {
        CHECK(shownNotation(score, {}, {0, 1}) == ShownNotation{NotationMode::Both, true, false});
        const std::vector<NotationOverride> both{{0, "Lead", NotationMode::Standard}, {1, "Bass", NotationMode::Standard}};
        CHECK(shownNotation(score, both, {0, 1}) == ShownNotation{NotationMode::Standard, true, false});
    }
    SECTION("tracks that disagree are mixed")
    {
        const auto shown = shownNotation(score, {{1, "Bass", NotationMode::Tab}}, {0, 1});
        CHECK(shown.available);
        CHECK(shown.mixed);
    }
    SECTION("a track without tablature does not count, in either direction")
    {
        // The piano is Standard; the lead is Both: no mix, because the toggles do not act on the piano.
        CHECK(shownNotation(score, {}, {0, 2}) == ShownNotation{NotationMode::Both, true, false});
        // Only a piano: not available, and the notation shown is its own (Standard).
        CHECK(shownNotation(score, {}, {2}) == ShownNotation{NotationMode::Standard, false, false});
        CHECK(shownNotation(score, {}, {}) == ShownNotation{NotationMode::Tab, false, false});
    }
}

TEST_CASE("withNotationForTracks sets every shown track that can show tablature", "[partconfig][shown]")
{
    const auto score = makeBand();
    const std::vector<NotationOverride> start{{1, "Bass", NotationMode::Tab}};

    auto list = withNotationForTracks(score, start, {0, 1, 2}, NotationMode::Standard);
    CHECK(effectiveNotation(score, list, 0) == NotationMode::Standard);
    CHECK(effectiveNotation(score, list, 1) == NotationMode::Standard);
    CHECK(effectiveNotation(score, list, 2) == NotationMode::Standard); // the piano is left alone
    CHECK(list.size() == 2);                                            // (no entry for the piano)
    CHECK(shownNotation(score, list, {0, 1, 2}) == ShownNotation{NotationMode::Standard, true, false});

    // The file default is stored as no override at all.
    list = withNotationForTracks(score, list, {0, 1}, NotationMode::Both);
    CHECK(list.empty());

    // From a mixed state the click sets all of them to the notation of the toggle.
    const std::vector<NotationOverride> mixed{{1, "Bass", NotationMode::Tab}};
    CHECK(shownNotation(score, mixed, {0, 1}).mixed);
    const auto tabs = withNotationForTracks(score, mixed, {0, 1}, NotationMode::Tab);
    CHECK(shownNotation(score, tabs, {0, 1}) == ShownNotation{NotationMode::Tab, true, false});
    const auto staves = withNotationForTracks(score, mixed, {0, 1}, NotationMode::Standard);
    CHECK(shownNotation(score, staves, {0, 1}) == ShownNotation{NotationMode::Standard, true, false});

    // Tracks that are not shown keep what they had.
    const auto partial = withNotationForTracks(score, {{0, "Lead", NotationMode::Tab}}, {1}, NotationMode::Standard);
    CHECK(effectiveNotation(score, partial, 0) == NotationMode::Tab);
    CHECK(effectiveNotation(score, partial, 1) == NotationMode::Standard);
}
