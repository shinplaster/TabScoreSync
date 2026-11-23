// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/notation/StaffBarAnalysis.h"

#include "core/notation/PitchCurves.h"

#include <algorithm>
#include <cstddef>

namespace tss::core
{

namespace
{

struct BeatRef
{
    std::size_t voice = 0;
    std::size_t beat = 0;
};

/** The pitch `shift` semitones from `pitch` (the written pitch of a note), spelled for the key like a note without a spelling. */
SpelledPitch shiftedPitch(const Track& track, const KeySignature& writtenKey, const SpelledPitch& pitch, int shift) noexcept
{
    if (shift == 0)
        return pitch;
    const KeySpelling preference = track.transposeChromatic != 0 ? writtenKey.transposeAs : KeySpelling::Unspecified;
    return spellMidi(midiOf(pitch) + shift, writtenKey.accidentalCount, preference);
}

} // namespace

StaffBar analyzeStaffBar(const Track& track, const Bar& bar, const KeySignature& writtenKey,
                         const std::optional<StaffBarPrevious>& previous, const StaffBarOptions& options)
{
    StaffBar out;
    out.clef = effectiveClef(bar.clef);
    out.keyAccidentalCount = std::clamp(writtenKey.accidentalCount, -7, 7);
    out.multiVoice = isMultiVoice(bar);
    const std::vector<StemDirection> voiceStems = voiceStemDirections(bar);
    if (previous)
    {
        out.hasPrevious = true;
        out.previousKeyAccidentalCount = std::clamp(previous->key.accidentalCount, -7, 7);
        out.previousClef = effectiveClef(previous->clef);
    }

    std::vector<BeatRef> order;
    out.voices.resize(bar.voices.size());
    for (std::size_t v = 0; v < bar.voices.size(); ++v)
    {
        out.voices[v].resize(bar.voices[v].beats.size());
        for (std::size_t b = 0; b < bar.voices[v].beats.size(); ++b)
            order.push_back({v, b});
    }

    // Time order for the accidentals: start, then grace beats first, then voice, then the order in the voice.
    std::stable_sort(order.begin(), order.end(),
                     [&](const BeatRef& a, const BeatRef& b)
                     {
                         const Beat& x = bar.voices[a.voice].beats[a.beat];
                         const Beat& y = bar.voices[b.voice].beats[b.beat];
                         if (const auto c = x.start <=> y.start; c != 0)
                             return c < 0;
                         const bool xGrace = x.grace != GraceType::None;
                         const bool yGrace = y.grace != GraceType::None;
                         if (xGrace != yGrace)
                             return xGrace;
                         if (a.voice != b.voice)
                             return a.voice < b.voice;
                         return a.beat < b.beat;
                     });

    BarAccidentals accidentals(out.keyAccidentalCount);
    std::size_t extraLeft = options.techniques ? options.extraNoteBudget : 0;
    std::size_t curvesLeft = options.techniques ? options.curveBudget : 0;
    for (const BeatRef& ref : order)
    {
        const Beat& beat = bar.voices[ref.voice].beats[ref.beat];
        StaffBeat& result = out.voices[ref.voice][ref.beat];
        const std::size_t count = beat.notes.size();
        result.notes.resize(count);
        // Under an octave line (Phase 7a) the notes are drawn one or two octaves away from their written pitch (Guitar Pro 8
        // writes the pitch without the shift).
        const int octaveShift = options.octaveLines ? ottavaDrawShift(beat.effects.ottava) : 0;
        for (std::size_t i = 0; i < count; ++i)
        {
            result.notes[i].pitch = writtenPitchOf(track, beat.notes[i], writtenKey);
            result.notes[i].pitch.octave = std::clamp(result.notes[i].pitch.octave + octaveShift, -2, 12);
        }

        // The techniques of Phase 4d-3: the pitch curves of the notes, the diamonds of the harmonics.
        std::vector<PitchCurve> curves;
        const bool techniques = options.techniques && count > 0 && beat.grace == GraceType::None;
        if (techniques)
        {
            curves.resize(count);
            for (std::size_t i = 0; i < count && curvesLeft > 0; ++i)
            {
                PitchCurve curve = bendPitchCurve(beat.notes[i].effects);
                if (curve.drawn() || curve.mainShift != 0)
                {
                    curves[i] = std::move(curve);
                    --curvesLeft;
                }
            }
            if (beat.effects.whammy && curvesLeft > 0)
            {
                std::optional<double> previousDestination;
                if (ref.beat > 0)
                {
                    const Beat& before = bar.voices[ref.voice].beats[ref.beat - 1];
                    if (before.grace == GraceType::None && before.effects.whammy)
                        previousDestination = before.effects.whammy->destinationValue;
                }
                PitchCurve whammy = whammyPitchCurve(*beat.effects.whammy, previousDestination);
                if (whammy.drawn() || whammy.mainShift != 0)
                {
                    // The whole beat moves; the line is drawn for the note on the side of the curve (opposite the stem).
                    std::vector<int> unmoved;
                    unmoved.reserve(count);
                    for (const StaffNote& n : result.notes)
                        unmoved.push_back(staffPosition(n.pitch, out.clef));
                    const StemDirection stem =
                        out.multiVoice ? voiceStems[ref.voice] : stemDirectionFor(unmoved);
                    std::size_t chosen = 0;
                    for (std::size_t i = 1; i < count; ++i)
                        if (stem == StemDirection::Down ? unmoved[i] > unmoved[chosen] : unmoved[i] < unmoved[chosen])
                            chosen = i;
                    if (!curves[chosen].drawn() && curves[chosen].mainShift == 0)
                    {
                        const int shift = whammy.mainShift;
                        for (std::size_t i = 0; i < count; ++i)
                        {
                            if (i == chosen)
                                continue;
                            curves[i] = PitchCurve{};
                            curves[i].mainShift = shift;
                        }
                        curves[chosen] = std::move(whammy);
                        --curvesLeft;
                    }
                }
            }
        }

        // 1. The small heads before the main heads (the written pitch of a note that starts bent), 2. the main heads, 3. the
        // diamonds of the harmonics, 4. the small heads after the main heads: the order of their x on the page.
        for (std::size_t i = 0; i < curves.size(); ++i)
        {
            if (!curves[i].hasPre)
                continue;
            StaffNoteCurve entry;
            entry.note = i;
            entry.hasPre = true;
            entry.pre.pitch = result.notes[i].pitch;
            entry.pre.position = staffPosition(entry.pre.pitch, out.clef);
            entry.pre.accidental = accidentals.decide(entry.pre.pitch, false);
            result.curves.push_back(std::move(entry));
        }
        std::vector<SpelledPitch> unmovedPitches;
        if (techniques)
            for (const StaffNote& n : result.notes)
                unmovedPitches.push_back(n.pitch);
        for (std::size_t i = 0; i < count; ++i)
        {
            const Note& note = beat.notes[i];
            StaffNote& sn = result.notes[i];
            if (techniques && curves[i].mainShift != 0)
                sn.pitch = shiftedPitch(track, writtenKey, sn.pitch, curves[i].mainShift);
            sn.position = staffPosition(sn.pitch, out.clef);
            const bool tieDestination = note.tie == TieState::Destination || note.tie == TieState::Both;
            sn.accidental = accidentals.decide(sn.pitch, tieDestination);
        }
        if (techniques)
        {
            for (std::size_t i = 0; i < count && extraLeft > 0; ++i)
            {
                const int distance = harmonicDiamondSemitones(track, beat.notes[i]);
                if (distance == 0)
                    continue;
                StaffNote diamond;
                diamond.pitch = shiftedPitch(track, writtenKey, result.notes[i].pitch, distance);
                diamond.position = staffPosition(diamond.pitch, out.clef);
                diamond.accidental = accidentals.decide(diamond.pitch, false);
                result.extra.push_back(diamond);
                result.extraSource.push_back(i);
                --extraLeft;
            }
            for (std::size_t i = 0; i < count; ++i)
            {
                if (!curves[i].drawn())
                    continue;
                StaffNoteCurve* entry = nullptr;
                for (StaffNoteCurve& c : result.curves)
                    if (c.note == i)
                        entry = &c;
                if (entry == nullptr)
                {
                    result.curves.emplace_back();
                    entry = &result.curves.back();
                    entry->note = i;
                }
                for (const CurveNode& node : curves[i].nodes)
                {
                    StaffCurveNode curveNode;
                    curveNode.pitch = shiftedPitch(track, writtenKey, unmovedPitches[i], node.shift);
                    curveNode.position = staffPosition(curveNode.pitch, out.clef);
                    curveNode.head = node.head;
                    if (node.head)
                        curveNode.accidental = accidentals.decide(curveNode.pitch, false);
                    entry->nodes.push_back(curveNode);
                }
            }
        }
    }

    // Stems and notehead sides need only the positions of one beat.
    std::vector<int> positions;
    for (std::size_t v = 0; v < out.voices.size(); ++v)
    {
        for (StaffBeat& beat : out.voices[v])
        {
            if (out.multiVoice)
                beat.stem = voiceStems[v]; // rests need the direction too
            if (beat.notes.empty())
                continue;
            positions.clear();
            for (const StaffNote& n : beat.notes)
                positions.push_back(n.position);
            for (const StaffNote& n : beat.extra)
                positions.push_back(n.position);
            const auto [lowest, highest] = std::minmax_element(positions.begin(), positions.end());
            beat.lowestPosition = *lowest;
            beat.highestPosition = *highest;
            beat.ledger = ledgerLinesFor(*lowest, *highest);
            beat.stem = out.multiVoice ? voiceStems[v] : stemDirectionFor(positions);
            const auto sides = noteheadSides(positions, beat.stem);
            for (std::size_t i = 0; i < beat.notes.size(); ++i)
                beat.notes[i].side = sides[i];
            for (std::size_t i = 0; i < beat.extra.size(); ++i)
                beat.extra[i].side = sides[beat.notes.size() + i];
        }
    }
    return out;
}

} // namespace tss::core
