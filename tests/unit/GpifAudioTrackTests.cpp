// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// The audio track of a Guitar Pro 8 score on hand-written GPIF: BackingTrack, Assets and the sync points of the master
// track, and what buildLoadedScore makes of them (the tempo of the standalone app follows the sync points; practice
// design 4.1, 4.2). The element names and the shapes of the values follow the structure of Guitar Pro 8.1 files (only
// the structure was read).

#include "TestSupport.h"

#include "core/score/LoadedScore.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>

using namespace tss::test;
using Catch::Approx;

namespace
{

bool anyWarningContains(const std::vector<std::string>& warnings, const std::string& text)
{
    return std::any_of(warnings.begin(), warnings.end(),
                       [&](const std::string& w) { return w.find(text) != std::string::npos; });
}

/** A BackingTrack element as Guitar Pro 8.1 writes it (plus whatever `extra` adds), and its Assets. */
std::string backingTrack(const std::string& padding,
                         const std::string& embeddedPath = "Content/Assets/0a1b2c3d-0000-4000-8000-00000000abcd.mp3",
                         const std::string& extra = "<Enabled>true</Enabled><Source>Local</Source>")
{
    return "<BackingTrack><IconId>21</IconId><Color>0 0 0</Color><Name>Audio Track</Name><ShortName>a.track</ShortName>"
           "<PlaybackState>Default</PlaybackState><ChannelStrip><Parameters>0.5 0.5</Parameters></ChannelStrip>" +
           extra +
           "<AssetId>0</AssetId><YouTubeVideoUrl></YouTubeVideoUrl><Filter>6</Filter><FramesPerPixel>400</"
           "FramesPerPixel>"
           "<FramePadding>" +
           padding +
           "</FramePadding><Semitones>0</Semitones><Cents>0</Cents></BackingTrack>"
           "<Assets><Asset id=\"0\"><OriginalFilePath>C:\\Users\\someone\\Music\\take.mp3</OriginalFilePath>"
           "<OriginalFileSha1>0a1b2c3d-0000-4000-8000-00000000abcd</OriginalFileSha1><EmbeddedFilePath>" +
           embeddedPath + "</EmbeddedFilePath></Asset></Assets>";
}

/**
 * A sync point automation as Guitar Pro 8.1 writes it: Automation/Bar is the index of the bar in the play order
 * (`playBar`, the master bar when -1), Value/BarIndex the master bar.
 */
std::string syncPoint(int bar, double position, int occurrence, long long frame, double modified,
                      double original = 120.0, int playBar = -1)
{
    const auto num = [](double v) { return juce::String(v, 6).toStdString(); };
    return "<Automation><Type>SyncPoint</Type><Linear>false</Linear><Bar>" +
           std::to_string(playBar < 0 ? bar : playBar) + "</Bar><Position>" + num(position) +
           "</Position><Visible>true</Visible><Value><BarIndex>" + std::to_string(bar) + "</BarIndex><BarOccurrence>" +
           std::to_string(occurrence) + "</BarOccurrence><ModifiedTempo>" + num(modified) +
           "</ModifiedTempo><OriginalTempo>" + num(original) + "</OriginalTempo><FrameOffset>" + std::to_string(frame) +
           "</FrameOffset></Value></Automation>";
}

std::string tempoAutomation(int bar, double bpm)
{
    return "<Automation><Type>Tempo</Type><Linear>false</Linear><Bar>" + std::to_string(bar) +
           "</Bar><Position>0</Position><Visible>true</Visible><Value>" + juce::String(bpm, 3).toStdString() +
           " 2</Value></Automation>";
}

/** `count` bars of 4/4, each with the default bar. */
GpifBuilder barsBuilder(int count)
{
    GpifBuilder g;
    g.masterBars.clear();
    for (int i = 0; i < count; ++i)
        g.masterBars += "<MasterBar><Time>4/4</Time><Bars>0</Bars></MasterBar>";
    return g;
}

} // namespace

TEST_CASE("GPIF audio track: BackingTrack, the matching asset and the sync points are read", "[gpif][audiosync]")
{
    auto g = barsBuilder(8);
    g.automations =
        tempoAutomation(0, 120) + syncPoint(0, 0.0, 0, 0, 120.0) + syncPoint(4, 0.5, 0, 441000, 110.25, 120.0);
    g.extraRoot = backingTrack("-66150");
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const auto& score = *r.score;

    REQUIRE(score.backingTrack.has_value());
    const auto& bt = *score.backingTrack;
    CHECK(bt.enabled);
    CHECK(bt.source == BackingTrackSource::Local);
    CHECK(bt.assetId == "0");
    CHECK(bt.framePadding == -66150.0);
    CHECK(bt.semitones == 0);
    CHECK(bt.cents == 0);
    CHECK_FALSE(bt.solo);
    CHECK(bt.embeddedFilePath == "Content/Assets/0a1b2c3d-0000-4000-8000-00000000abcd.mp3");
    // The author's own path (OriginalFilePath) is not kept anywhere in the model.
    CHECK(describeModel(score).find("someone") == std::string::npos);

    REQUIRE(score.syncPoints.size() == 2);
    CHECK(score.syncPoints[1].barIndex == 4);
    CHECK(score.syncPoints[1].positionRatio == 0.5);
    CHECK(score.syncPoints[1].barOccurrence == 0);
    CHECK(score.syncPoints[1].frameOffset == 441000.0);
    CHECK(score.syncPoints[1].modifiedTempo == Approx(110.25));
    CHECK(score.syncPoints[1].originalTempo == Approx(120.0));
    // The tempo automation is still read as before.
    REQUIRE(score.tempos.size() == 1);
    CHECK(score.tempos[0].bpmQuarter == 120.0);
    CHECK(r.warnings.empty());
}

TEST_CASE("GPIF audio track: none without a BackingTrack element", "[gpif][audiosync]")
{
    const auto r = loadFromZip(barsBuilder(2).str());
    REQUIRE(r.ok());
    CHECK_FALSE(r.score->backingTrack.has_value());
    CHECK(r.score->syncPoints.empty());
}

TEST_CASE("GPIF audio track: states and sources", "[gpif][audiosync]")
{
    auto g = barsBuilder(2);
    g.extraRoot = backingTrack("0", "Content/Assets/a.wav",
                               "<Enabled>false</Enabled><Source>YouTube</Source><Semitones>99</Semitones>");
    // Replace the PlaybackState (the helper writes Default) and add out-of-range values.
    g.extraRoot = juce::String(g.extraRoot)
                      .replace("<PlaybackState>Default", "<PlaybackState>Solo")
                      .replace("<Cents>0</Cents>", "<Cents>-500</Cents>")
                      .toStdString();
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const auto& bt = *r.score->backingTrack;
    CHECK_FALSE(bt.enabled);
    CHECK(bt.source == BackingTrackSource::Other);
    CHECK(bt.solo);
    CHECK(bt.cents == -100);
    // The second Semitones element of the helper (0) comes after the first (99): getChildByName takes the first.
    CHECK(bt.semitones == 48);
}

TEST_CASE("GPIF audio track: an asset path outside Content/Assets is refused", "[gpif][audiosync][robustness]")
{
    const char* refused[] = {"../evil.wav",
                             "Content/Assets/../score.gpif",
                             "Content/Assets/sub/a.wav",
                             "Content/Assets/..",
                             "Content/Assets/.hidden",
                             "Content/Assets/",
                             "Content\\Assets\\a.wav",
                             "C:/Content/Assets/a.wav",
                             "/Content/Assets/a.wav",
                             "content/assets/a.wav",
                             "Content/Assets/a b.wav",
                             "Content/Assets/a:b.wav"};
    for (const char* path : refused)
    {
        CAPTURE(path);
        auto g = barsBuilder(1);
        g.extraRoot = backingTrack("0", path);
        const auto r = loadFromZip(g.str());
        REQUIRE(r.ok());
        REQUIRE(r.score->backingTrack.has_value());
        CHECK(r.score->backingTrack->embeddedFilePath.empty());
        CHECK(anyWarningContains(r.warnings, "unusual path"));
    }

    // Too long, also when the cut of the text falls inside a multi-byte character.
    auto g = barsBuilder(1);
    g.extraRoot = backingTrack("0", "Content/Assets/" + std::string(GpifParser::kMaxEmbeddedPathBytes, 'a'));
    auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(r.score->backingTrack->embeddedFilePath.empty());
    const std::string longest = "Content/Assets/" + std::string(GpifParser::kMaxEmbeddedPathBytes - 15, 'a');
    // 259 bytes, then an e-acute across the cut at kMaxEmbeddedPathBytes + 4 (260): the cut leaves 259 bytes, still
    // refused.
    g.extraRoot = backingTrack("0", longest + "aaa\xC3\xA9");
    r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(r.score->backingTrack->embeddedFilePath.empty());
    g.extraRoot = backingTrack("0", longest);
    r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(r.score->backingTrack->embeddedFilePath == longest);

    // A file without its audio (Guitar Pro writes an empty path): no warning, no path.
    g.extraRoot = backingTrack("0", "");
    r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(r.score->backingTrack->embeddedFilePath.empty());
    CHECK(r.warnings.empty());

    // An extension-less name (seen for MP3) is fine.
    g.extraRoot = backingTrack("0", "Content/Assets/0a1b2c3d-0000-4000-8000-00000000abcd");
    r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(r.score->backingTrack->embeddedFilePath == "Content/Assets/0a1b2c3d-0000-4000-8000-00000000abcd");
}

TEST_CASE("GPIF audio track: the asset must match the AssetId", "[gpif][audiosync]")
{
    auto g = barsBuilder(1);
    g.extraRoot = juce::String(backingTrack("0")).replace("<AssetId>0</AssetId>", "<AssetId>7</AssetId>").toStdString();
    auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(r.score->backingTrack->assetId == "7");
    CHECK(r.score->backingTrack->embeddedFilePath.empty());

    g.extraRoot = juce::String(backingTrack("0")).replace("<AssetId>0</AssetId>", "").toStdString();
    r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(r.score->backingTrack->assetId.empty());
    CHECK(r.score->backingTrack->embeddedFilePath.empty());

    g.extraRoot =
        juce::String(backingTrack("0"))
            .replace("<AssetId>0</AssetId>", "<AssetId>" + juce::String::repeatedString("x", 500) + "</AssetId>")
            .toStdString();
    r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(r.score->backingTrack->assetId.size() == GpifParser::kMaxAssetIdBytes);
}

TEST_CASE("GPIF audio track: FramePadding and FrameOffset are clamped, odd values warned",
          "[gpif][audiosync][robustness]")
{
    auto g = barsBuilder(2);
    g.automations = syncPoint(0, 0.0, 0, 0, 120.0) +
                    juce::String(syncPoint(1, 0.0, 0, 0, 120.0))
                        .replace("<FrameOffset>0</FrameOffset>", "<FrameOffset>1e300</FrameOffset>")
                        .toStdString();
    g.extraRoot = backingTrack("-1e300");
    auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(r.score->backingTrack->framePadding == -kMaxAudioFrames);
    REQUIRE(r.score->syncPoints.size() == 2);
    CHECK(r.score->syncPoints[1].frameOffset == kMaxAudioFrames);

    g.extraRoot = backingTrack("nan");
    r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(r.score->backingTrack->framePadding == 0.0);
    CHECK(anyWarningContains(r.warnings, "FramePadding"));
}

TEST_CASE("GPIF sync points: unusable ones are skipped with a warning", "[gpif][audiosync][robustness]")
{
    auto g = barsBuilder(4);
    const auto replaced = [](const std::string& xml, const char* from, const char* to)
    { return juce::String(xml).replace(from, to).toStdString(); };
    const std::string good = syncPoint(1, 0.25, 0, 44100, 120.0);
    g.automations =
        good + replaced(replaced(good, "<Value>", "<NotValue>"), "</Value>", "</NotValue>") +    // no Value element
        replaced(good, "<BarOccurrence>0", "<BarOccurrence>-1") +                                // negative occurrence
        replaced(good, "<FrameOffset>44100", "<FrameOffset>abc") +                               // no frame
        replaced(replaced(good, "<Bar>1</Bar>", "<Bar>9</Bar>"), "<BarIndex>1", "<BarIndex>9") + // outside
        replaced(good, "<BarIndex>1</BarIndex>", "") +                     // BarIndex missing: skipped
        replaced(good, "<BarIndex>1", "<BarIndex>x") +                     // BarIndex unreadable: skipped
        replaced(good, "<Bar>1</Bar>", "<Bar>3</Bar>") +                   // Bar is the play order: BarIndex is used
        replaced(good, "<ModifiedTempo>120.000000", "<ModifiedTempo>-3") + // unusable tempo: kept without it
        replaced(good, "<Position>0.250000", "<Position>7") +              // clamped to 1
        replaced(good, "<BarOccurrence>0", "<BarOccurrence>x") +           // unreadable occurrence: skipped
        replaced(good, "<Position>0.250000", "<Position>abc") +            // unreadable position: start of the bar
        replaced(good, "<BarOccurrence>0</BarOccurrence>", "");            // no occurrence: the first pass
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const auto& sps = r.score->syncPoints;
    REQUIRE(sps.size() == 6);
    CHECK(sps[4].positionRatio == 0.0);
    CHECK(sps[5].barOccurrence == 0);
    CHECK(anyWarningContains(r.warnings, "invalid position"));
    for (const auto& sp : sps)
        CHECK(sp.barIndex == 1);
    CHECK_FALSE(sps[2].modifiedTempo.has_value());
    CHECK(sps[2].originalTempo == Approx(120.0));
    CHECK(sps[3].positionRatio == 1.0);
    CHECK(anyWarningContains(r.warnings, "Sync point without a value"));
    CHECK(anyWarningContains(r.warnings, "bar occurrence or frame offset"));
    CHECK(anyWarningContains(r.warnings, "outside the score"));
}

TEST_CASE("GPIF sync points: at most kMaxSyncPoints are read", "[gpif][audiosync][robustness]")
{
    auto g = barsBuilder(1);
    g.automations = repeated(syncPoint(0, 0.0, 0, 0, 120.0), GpifParser::kMaxSyncPoints + 5);
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(r.score->syncPoints.size() == GpifParser::kMaxSyncPoints);
    CHECK(anyWarningContains(r.warnings, "more than"));
}

TEST_CASE("buildLoadedScore: the standalone tempo follows the sync points of the audio track",
          "[score][loaded][audiosync]")
{
    // Score tempo 100 everywhere; the audio says bar 1 at 1.5 s, bar 3 at 5.5 s (8 quarters in 4 s: 120), 90 after.
    auto g = barsBuilder(6);
    g.automations =
        tempoAutomation(0, 100) + syncPoint(0, 0.0, 0, 0, 120.0, 100.0) + syncPoint(2, 0.0, 0, 4 * 44100, 90.0, 100.0);
    g.extraRoot = backingTrack(std::to_string(-1.5 * 44100));
    const auto zip = makeZip({{"Content/score.gpif", g.str()}});

    auto loaded = buildLoadedScore(juce::File(), loadScore(zip.getData(), zip.getSize()));
    REQUIRE(loaded != nullptr);
    for (const bool expand : {true, false})
    {
        CAPTURE(expand);
        CHECK(loaded->tempoFromSyncPoints(expand));
        const auto& map = loaded->tempoMap(expand);
        CHECK(map.bpmAt(1.0) == Approx(120.0));
        CHECK(map.bpmAt(10.0) == Approx(90.0));
        // Only the play order is aligned with the audio.
        CHECK(loaded->audioSyncMap(expand).audioAligned() == expand);
        if (expand)
        {
            CHECK(loaded->audioSyncMap(expand).audioOffsetSeconds() == Approx(1.5));
            CHECK(loaded->audioSyncMap(expand).audioSecondsAtPpq(8.0).value() == Approx(5.5));
        }
        // The metronome follows the same tempo: the click of bar 3 is 4 s after the start.
        const auto& clicks = loaded->clickSchedule(expand).clicks;
        const auto bar3 = std::find_if(clicks.begin(), clicks.end(), [](const auto& c) { return c.ppq == 8.0; });
        REQUIRE(bar3 != clicks.end());
        CHECK(bar3->seconds == Approx(4.0));
    }
    CHECK(loaded->warningCount() == 0);

    // A switched-off audio track still gives the tempo (decision Q4).
    g.extraRoot = juce::String(g.extraRoot).replace("<Enabled>true", "<Enabled>false").toStdString();
    const auto zipOff = makeZip({{"Content/score.gpif", g.str()}});
    auto off = buildLoadedScore(juce::File(), loadScore(zipOff.getData(), zipOff.getSize()));
    REQUIRE(off != nullptr);
    CHECK(off->tempoFromSyncPoints(true));
    CHECK(off->tempoMap(true).bpmAt(1.0) == Approx(120.0));

    // The plugin build asks for no tempo maps: nothing changes there.
    auto plugin = buildLoadedScore(juce::File(), loadScore(zip.getData(), zip.getSize()), nullptr, false);
    REQUIRE(plugin != nullptr);
    CHECK_FALSE(plugin->tempoFromSyncPoints(true));
    CHECK_FALSE(plugin->tempoFromSyncPoints(false));
    CHECK(plugin->tempoMap(true).bpmAt(1.0) == 120.0);
    CHECK(plugin->expandedSyncMap.empty());
    CHECK(plugin->warningCount() == 0);
}

TEST_CASE("buildLoadedScore: without usable sync points the score's tempo is kept", "[score][loaded][audiosync]")
{
    auto g = barsBuilder(4);
    g.automations = tempoAutomation(0, 100);
    g.extraRoot = backingTrack("0");
    const auto zip = makeZip({{"Content/score.gpif", g.str()}});
    auto loaded = buildLoadedScore(juce::File(), loadScore(zip.getData(), zip.getSize()));
    REQUIRE(loaded != nullptr);
    CHECK_FALSE(loaded->tempoFromSyncPoints(true));
    CHECK(loaded->tempoMap(true).bpmAt(1.0) == 100.0);
}

TEST_CASE("buildLoadedScore: sync points on later passes need the play order", "[score][loaded][audiosync][repeats]")
{
    // ||: bar 1 - bar 2 :|| x2, bar 3. The second pass of bar 1 has a sync point.
    auto g = barsBuilder(0);
    g.masterBars =
        "<MasterBar><Time>4/4</Time><Bars>0</Bars><Repeat start=\"true\" end=\"false\" count=\"0\"/></MasterBar>"
        "<MasterBar><Time>4/4</Time><Bars>0</Bars><Repeat start=\"false\" end=\"true\" count=\"2\"/></MasterBar>"
        "<MasterBar><Time>4/4</Time><Bars>0</Bars></MasterBar>";
    g.automations = syncPoint(0, 0.0, 0, 0, 120.0) + syncPoint(0, 0.0, 1, 4 * 44100, 120.0, 120.0, 2) +
                    syncPoint(2, 0.0, 0, 6 * 44100, 120.0, 120.0, 4) +
                    syncPoint(1, 0.0, 4, 9 * 44100, 120.0); // pass 5 of bar 2: none
    g.extraRoot = backingTrack("0");
    const auto zip = makeZip({{"Content/score.gpif", g.str()}});
    auto loaded = buildLoadedScore(juce::File(), loadScore(zip.getData(), zip.getSize()));
    REQUIRE(loaded != nullptr);
    REQUIRE(loaded->expandedTimeline.entries().size() == 5);
    CHECK(loaded->expandedSyncMap.points().size() == 3);
    CHECK(loaded->expandedTempoMap.bpmAt(1.0) == Approx(120.0)); // 8 quarters in 4 s
    CHECK(loaded->expandedTempoMap.bpmAt(9.0) == Approx(240.0)); // 8 quarters in 2 s
    // The score order: the second pass is not there (by design, no warning for it); the expanded map warns about
    // pass 5.
    CHECK(loaded->flatSyncMap.unplacedCount() == 2);
    // ...and takes the ModifiedTempo of its points, not the gap between them (bar 1 to bar 3 is 8 quarters in 6 s of
    // audio because of the replayed bars: 80 BPM would be wrong).
    CHECK(loaded->tempoFromSyncPoints(false));
    CHECK(loaded->flatTempoMap.bpmAt(1.0) == 120.0);
    CHECK(loaded->flatTempoMap.bpmAt(9.0) == 120.0);
    CHECK(
        anyWarningContains(loaded->expansionWarnings, "1 sync point(s) of the audio track are not in the play order"));
}
