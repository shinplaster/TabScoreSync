// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/timeline/RepeatExpander.h"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <limits>
#include <optional>

namespace tss::core
{

namespace
{

constexpr int kMaskBits = 32;
/** At most this many repeat sections are open at once (bounds the walk's memory for hostile files). */
constexpr std::size_t kMaxRepeatNesting = 64;

bool isMaskBitSet(std::uint32_t mask, int pass)
{
    return pass >= 1 && pass <= kMaskBits && ((mask >> (pass - 1)) & 1u) != 0;
}

/** The highest pass whose bit is set (0 for an empty mask). */
int highestPass(std::uint32_t mask)
{
    int pass = 0;
    for (; mask != 0; mask >>= 1)
        ++pass;
    return pass;
}

enum class JumpTarget
{
    ScoreStart,
    Segno,
    SegnoSegno
};

enum class JumpMode
{
    Plain,
    AlFine,
    AlCoda,
    AlDoubleCoda
};

struct JumpInfo
{
    JumpTarget target = JumpTarget::ScoreStart;
    JumpMode mode = JumpMode::Plain;
};

/** Classification of the D.C./D.S./D.S.S. kinds; nullopt for To Coda / To Double Coda. */
std::optional<JumpInfo> describeJump(DirectionJump jump)
{
    switch (jump)
    {
    case DirectionJump::DaCapo:
        return JumpInfo{JumpTarget::ScoreStart, JumpMode::Plain};
    case DirectionJump::DaCapoAlCoda:
        return JumpInfo{JumpTarget::ScoreStart, JumpMode::AlCoda};
    case DirectionJump::DaCapoAlDoubleCoda:
        return JumpInfo{JumpTarget::ScoreStart, JumpMode::AlDoubleCoda};
    case DirectionJump::DaCapoAlFine:
        return JumpInfo{JumpTarget::ScoreStart, JumpMode::AlFine};
    case DirectionJump::DaSegno:
        return JumpInfo{JumpTarget::Segno, JumpMode::Plain};
    case DirectionJump::DaSegnoAlCoda:
        return JumpInfo{JumpTarget::Segno, JumpMode::AlCoda};
    case DirectionJump::DaSegnoAlDoubleCoda:
        return JumpInfo{JumpTarget::Segno, JumpMode::AlDoubleCoda};
    case DirectionJump::DaSegnoAlFine:
        return JumpInfo{JumpTarget::Segno, JumpMode::AlFine};
    case DirectionJump::DaSegnoSegno:
        return JumpInfo{JumpTarget::SegnoSegno, JumpMode::Plain};
    case DirectionJump::DaSegnoSegnoAlCoda:
        return JumpInfo{JumpTarget::SegnoSegno, JumpMode::AlCoda};
    case DirectionJump::DaSegnoSegnoAlDoubleCoda:
        return JumpInfo{JumpTarget::SegnoSegno, JumpMode::AlDoubleCoda};
    case DirectionJump::DaSegnoSegnoAlFine:
        return JumpInfo{JumpTarget::SegnoSegno, JumpMode::AlFine};
    case DirectionJump::DaCoda:
    case DirectionJump::DaDoubleCoda:
        return std::nullopt;
    }
    return std::nullopt;
}

bool hasTarget(const MasterBar& bar, DirectionTarget target)
{
    return std::find(bar.targets.begin(), bar.targets.end(), target) != bar.targets.end();
}

/** Index of the first bar that carries the target, or -1. */
int findTarget(const std::vector<MasterBar>& bars, DirectionTarget target)
{
    for (std::size_t i = 0; i < bars.size(); ++i)
    {
        if (hasTarget(bars[i], target))
            return static_cast<int>(i);
    }
    return -1;
}

const char* jumpName(DirectionJump jump)
{
    switch (jump)
    {
    case DirectionJump::DaCapo:
        return "D.C.";
    case DirectionJump::DaCapoAlCoda:
        return "D.C. al Coda";
    case DirectionJump::DaCapoAlDoubleCoda:
        return "D.C. al Double Coda";
    case DirectionJump::DaCapoAlFine:
        return "D.C. al Fine";
    case DirectionJump::DaSegno:
        return "D.S.";
    case DirectionJump::DaSegnoAlCoda:
        return "D.S. al Coda";
    case DirectionJump::DaSegnoAlDoubleCoda:
        return "D.S. al Double Coda";
    case DirectionJump::DaSegnoAlFine:
        return "D.S. al Fine";
    case DirectionJump::DaSegnoSegno:
        return "D.S.S.";
    case DirectionJump::DaSegnoSegnoAlCoda:
        return "D.S.S. al Coda";
    case DirectionJump::DaSegnoSegnoAlDoubleCoda:
        return "D.S.S. al Double Coda";
    case DirectionJump::DaSegnoSegnoAlFine:
        return "D.S.S. al Fine";
    case DirectionJump::DaCoda:
        return "To Coda";
    case DirectionJump::DaDoubleCoda:
        return "To Double Coda";
    }
    return "jump";
}

class Walker
{
public:
    Walker(const ScoreModel& score, const CancellationToken* cancelToken)
        : bars(score.masterBars)
        , cancel(cancelToken)
        , barCount(static_cast<int>(std::min<std::size_t>(score.masterBars.size(),
                                                          static_cast<std::size_t>(std::numeric_limits<int>::max()))))
    {
    }

    ExpansionResult run()
    {
        if (isCancelled(cancel))
        {
            result.cancelled = true;
            return std::move(result);
        }

        prepare();

        const std::size_t outputLimit = std::min(bars.size() * kMaxExpansionFactor, kMaxExpandedBars);
        int i = 0;
        bool viaRepeatBack = false;
        std::size_t steps = 0;

        while (i >= 0 && i < barCount)
        {
            if (result.bars.size() >= outputLimit)
            {
                truncate("Repeat expansion stopped: the playback order became too long.");
                break;
            }
            if (++steps > kMaxExpansionSteps)
            {
                truncate("Repeat expansion stopped: too many steps.");
                break;
            }
            if (steps % kCancelPollSteps == 0 && isCancelled(cancel))
            {
                result.cancelled = true;
                break;
            }

            const auto idx = static_cast<std::size_t>(i);
            const MasterBar& bar = bars[idx];

            // A section kept open for a later ending of its group closes once the walk has left the group.
            while (!sections.empty() && sections.back().endingGroupEnd >= 0 && i > sections.back().endingGroupEnd)
                closeSection();

            // A repeat start that is reached sequentially or by a jump opens a section (nested in the open ones); one that
            // is reached by its own repeat-back keeps its pass.
            if (bar.repeatStart && !viaRepeatBack)
            {
                lastSectionStart = i;
                // (A start that no repeat end closes only marks where a stray repeat end goes back to.)
                if (closedStart[idx])
                    openSection(i);
            }
            viaRepeatBack = false;

            const int pass = currentPass();
            const std::uint32_t endingMask = endingMasks[idx];
            if (endingMask != 0 && !isMaskBitSet(endingMask, pass))
            {
                // Not this pass's ending. When the bar would close the section, the section is over (its last pass
                // goes on through the endings after it), unless a later ending of the group is this pass's.
                if (bar.repeatEndCount > 0 && !sections.empty())
                {
                    if (pass < repeatLimit(idx) && isMaskBitSet(laterEndings[idx], pass))
                        sections.back().endingGroupEnd = groupEnds[idx];
                    else
                        closeSection();
                }
                ++i;
                continue;
            }

            result.bars.push_back(ExpandedBar{i, pass});

            if (fineArmed && hasTarget(bar, DirectionTarget::Fine))
                break;

            if (bar.repeatEndCount > 0)
            {
                if (sections.empty())
                {
                    // A repeat end without an open start: back to the start of the last section (the start of the score
                    // when there was none), with the pass the walk has.
                    sections.push_back(Section{lastSectionStart, outerPass});
                }
                Section& section = sections.back();
                if (section.pass < repeatLimit(idx))
                {
                    ++section.pass;
                    i = section.start;
                    viaRepeatBack = true;
                    continue;
                }
                closeSection();
            }

            const int target = evaluateJumps(i);
            if (target >= 0)
            {
                // After a jump the repeats are played again as written (verified in Guitar Pro 8): the walk starts fresh.
                sections.clear();
                outerPass = 1;
                lastSectionStart = nearestStart[static_cast<std::size_t>(target)];
                i = target;
                continue;
            }
            ++i;
        }

        return std::move(result);
    }

private:
    const std::vector<MasterBar>& bars;
    const CancellationToken* cancel;
    int barCount;
    ExpansionResult result;

    /** An open repeat section: the bar of its repeat start and its current pass. */
    struct Section
    {
        int start = 0;
        int pass = 1;
        // When a skipped ending bar kept the section open for a later ending of its group: the last bar of that group.
        int endingGroupEnd = -1;
    };
    // The open sections, innermost last (repeats nest, as Guitar Pro 8 plays them).
    std::vector<Section> sections;
    // The pass of the bars outside every open section: the last pass of the section that closed last (the bars after a
    // repeat carry it, so the endings after it see the pass that ended the repeat).
    int outerPass = 1;
    // The last repeat start reached (where a repeat end without an open section goes back to).
    int lastSectionStart = 0;
    // Per bar: true for a repeat start that a later repeat end closes (matched like brackets, in score order).
    std::vector<char> closedStart;
    // Per bar: the nearest repeat start at or before it (scoreStart when there is none).
    std::vector<int> nearestStart;
    // The first bar of the score as a jump target: bar 1, or bar 2 after a pickup (Guitar Pro 8 does not play a pickup
    // again after a D.C.).
    int scoreStart = 0;
    std::vector<std::uint16_t> takenJumps; // bit = DirectionJump value, per bar
    // Per bar: the alternate endings it belongs to. Bars without endings of their own between an ending without a
    // repeat end and the next ending belong to the first one, up to the repeat end that closes it (Guitar Pro 8 skips
    // them on the other passes: repeat_endings bars 14-15).
    std::vector<std::uint32_t> endingMasks;
    // Per bar with endings: the passes of all the endings of its group (the consecutive ending bars around it; a
    // repeat start begins a new group), the passes of the ones after it, and the last bar of the group.
    std::vector<std::uint32_t> groupEndings;
    std::vector<std::uint32_t> laterEndings;
    std::vector<int> groupEnds;
    int segnoBar = -1;
    int segnoSegnoBar = -1;
    int codaBar = -1;
    int doubleCodaBar = -1;

    bool fineArmed = false;
    bool codaArmed = false;
    bool doubleCodaArmed = false;

    void prepare()
    {
        const auto n = static_cast<std::size_t>(barCount);
        takenJumps.assign(n, 0);
        scoreStart = (n > 1 && bars.front().isPickup()) ? 1 : 0;
        lastSectionStart = scoreStart;

        closedStart.assign(n, 0);
        nearestStart.assign(n, scoreStart);
        std::vector<int> open;
        int nearest = scoreStart;
        for (std::size_t i = 0; i < n; ++i)
        {
            if (bars[i].repeatStart)
            {
                open.push_back(static_cast<int>(i));
                nearest = static_cast<int>(i);
            }
            nearestStart[i] = nearest;
            if (bars[i].repeatEndCount > 0 && !open.empty())
            {
                closedStart[static_cast<std::size_t>(open.back())] = 1;
                open.pop_back();
            }
        }

        prepareEndings();

        segnoBar = findTarget(bars, DirectionTarget::Segno);
        segnoSegnoBar = findTarget(bars, DirectionTarget::SegnoSegno);
        codaBar = findTarget(bars, DirectionTarget::Coda);
        doubleCodaBar = findTarget(bars, DirectionTarget::DoubleCoda);
    }

    void prepareEndings()
    {
        const auto n = static_cast<std::size_t>(barCount);
        endingMasks.assign(n, 0);
        for (std::size_t i = 0; i < n; ++i)
            endingMasks[i] = bars[i].alternateEndingsMask;
        for (std::size_t i = 0; i < n; ++i)
        {
            if (bars[i].alternateEndingsMask == 0 || bars[i].repeatEndCount > 0)
                continue;
            // (Each scan stops at the next ending bar, so the scans together look at every bar at most once.)
            for (std::size_t j = i + 1; j < n && bars[j].alternateEndingsMask == 0 && !bars[j].repeatStart; ++j)
            {
                if (bars[j].repeatEndCount > 0)
                {
                    // Only between two endings: the bars after the last ending are played on every pass.
                    const bool endingFollows =
                        j + 1 < n && bars[j + 1].alternateEndingsMask != 0 && !bars[j + 1].repeatStart;
                    if (endingFollows)
                    {
                        for (std::size_t k = i + 1; k <= j; ++k)
                            endingMasks[k] = bars[i].alternateEndingsMask;
                    }
                    break;
                }
            }
        }

        groupEndings.assign(n, 0);
        laterEndings.assign(n, 0);
        groupEnds.assign(n, -1);
        std::size_t groupBegin = 0;
        for (std::size_t i = 0; i <= n; ++i)
        {
            const bool inGroup = i < n && endingMasks[i] != 0 && !(bars[i].repeatStart && i > groupBegin);
            if (inGroup && (i == groupBegin || endingMasks[i - 1] != 0))
                continue;
            // The group [groupBegin, i) ends here.
            std::uint32_t after = 0;
            for (std::size_t k = i; k > groupBegin; --k)
            {
                laterEndings[k - 1] = after;
                after |= endingMasks[k - 1];
            }
            for (std::size_t k = groupBegin; k < i; ++k)
            {
                groupEndings[k] = after;
                groupEnds[k] = static_cast<int>(i) - 1;
            }
            groupBegin = (i < n && endingMasks[i] != 0) ? i : i + 1;
        }
    }

    /**
     * The number of passes a repeat end on `bar` plays: its count, or more when the endings of its group go further
     * (Guitar Pro 8 plays every ending: repeat_endings plays 8 passes although its repeat ends say 2).
     */
    int repeatLimit(std::size_t bar) const
    {
        return std::max(bars[bar].repeatEndCount, highestPass(groupEndings[bar]));
    }

    /** Opens the section of the repeat start at `bar` (a start that is open already is reopened: its pass starts again). */
    void openSection(int bar)
    {
        const auto open = std::find_if(sections.begin(), sections.end(), [bar](const Section& s) { return s.start == bar; });
        sections.erase(open, sections.end());
        if (sections.size() >= kMaxRepeatNesting)
            sections.erase(sections.begin()); // (hostile nesting: the outermost is forgotten)
        sections.push_back(Section{bar, 1});
    }

    /** Closes the innermost section: its pass becomes the pass of the bars after it when no outer section is open. */
    void closeSection()
    {
        outerPass = sections.back().pass;
        lastSectionStart = sections.back().start;
        sections.pop_back();
    }

    int currentPass() const
    {
        return sections.empty() ? outerPass : sections.back().pass;
    }

    void warn(const std::string& message)
    {
        if (result.warnings.size() < kMaxExpansionWarnings)
            result.warnings.push_back(message);
    }

    void truncate(const char* message)
    {
        result.truncated = true;
        warn(message);
    }

    bool isTaken(int bar, DirectionJump jump) const
    {
        return (takenJumps[static_cast<std::size_t>(bar)] & (1u << static_cast<unsigned>(jump))) != 0;
    }

    void markTaken(int bar, DirectionJump jump)
    {
        takenJumps[static_cast<std::size_t>(bar)] |= static_cast<std::uint16_t>(1u << static_cast<unsigned>(jump));
    }

    /** Returns the bar to continue at, or -1 to continue with the next bar. */
    int evaluateJumps(int barIndex)
    {
        const MasterBar& bar = bars[static_cast<std::size_t>(barIndex)];
        if (bar.jumps.empty())
            return -1;

        // An active To Coda / To Double Coda wins over everything else.
        for (const DirectionJump jump : bar.jumps)
        {
            const bool isCoda = jump == DirectionJump::DaCoda;
            const bool isDoubleCoda = jump == DirectionJump::DaDoubleCoda;
            if (!(isCoda || isDoubleCoda) || isTaken(barIndex, jump))
                continue;
            if (isCoda ? !codaArmed : !doubleCodaArmed)
                continue;
            markTaken(barIndex, jump);
            const int target = isCoda ? codaBar : doubleCodaBar;
            if (target < 0)
            {
                warn(std::string(jumpName(jump)) + " ignored: there is no matching Coda sign.");
                continue;
            }
            return target;
        }

        // Otherwise the first D.C./D.S./D.S.S. that has not fired yet.
        for (const DirectionJump jump : bar.jumps)
        {
            const auto info = describeJump(jump);
            if (!info || isTaken(barIndex, jump))
                continue;
            markTaken(barIndex, jump);
            int target = -1;
            switch (info->target)
            {
            case JumpTarget::ScoreStart:
                target = scoreStart;
                break;
            case JumpTarget::Segno:
                target = segnoBar;
                break;
            case JumpTarget::SegnoSegno:
                target = segnoSegnoBar;
                break;
            }
            if (target < 0)
            {
                warn(std::string(jumpName(jump)) + " ignored: the target sign is missing.");
                continue;
            }
            switch (info->mode)
            {
            case JumpMode::Plain:
                break;
            case JumpMode::AlFine:
                fineArmed = true;
                break;
            case JumpMode::AlCoda:
                codaArmed = true;
                break;
            case JumpMode::AlDoubleCoda:
                doubleCodaArmed = true;
                break;
            }
            return target;
        }
        return -1;
    }
};

} // namespace

ExpansionResult expandRepeats(const ScoreModel& score, const CancellationToken* cancel)
{
    try
    {
        return Walker(score, cancel).run();
    }
    catch (const std::exception&)
    {
        ExpansionResult failed;
        failed.truncated = true;
        failed.warnings.emplace_back("Repeat expansion failed (out of memory).");
        return failed;
    }
}

ExpansionResult identityExpansion(const ScoreModel& score)
{
    try
    {
        ExpansionResult result;
        const std::size_t count = std::min(score.masterBars.size(), kMaxExpandedBars);
        result.bars.reserve(count);
        for (std::size_t i = 0; i < count; ++i)
            result.bars.push_back(ExpandedBar{static_cast<int>(i), 1});
        if (count < score.masterBars.size())
        {
            result.truncated = true;
            result.warnings.emplace_back("The score has too many bars; the playback order was cut off.");
        }
        return result;
    }
    catch (const std::exception&)
    {
        ExpansionResult failed;
        failed.truncated = true;
        failed.warnings.emplace_back("Playback order could not be built (out of memory).");
        return failed;
    }
}

} // namespace tss::core
