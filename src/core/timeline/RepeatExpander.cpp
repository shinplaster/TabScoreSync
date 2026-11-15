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

bool isMaskBitSet(std::uint32_t mask, int pass)
{
    return pass >= 1 && pass <= kMaskBits && ((mask >> (pass - 1)) & 1u) != 0;
}

/** Highest 1-based pass number named by the mask (0 for an empty mask). */
int highestMaskPass(std::uint32_t mask)
{
    int highest = 0;
    for (int bit = 0; bit < kMaskBits; ++bit)
    {
        if (((mask >> bit) & 1u) != 0)
            highest = bit + 1;
    }
    return highest;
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
        int pass = 1;
        int sectionStart = 0;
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

            if (bar.repeatStart && !viaRepeatBack)
            {
                sectionStart = i;
                pass = 1;
            }
            viaRepeatBack = false;

            // Alternate endings. Before a jump the pass decides; after a jump each repeat section is
            // played once as its final pass (UNVERIFIED convention, see the header).
            int emittedPass = pass;
            if (jumpTaken)
                emittedPass = 1;
            if (bar.alternateEndingsMask != 0)
            {
                if (jumpTaken)
                    emittedPass = finalPassOfSection[static_cast<std::size_t>(sectionStartOf[idx])];
                if (!isMaskBitSet(bar.alternateEndingsMask, emittedPass))
                {
                    ++i;
                    continue;
                }
            }

            result.bars.push_back(ExpandedBar{i, emittedPass});

            if (fineArmed && hasTarget(bar, DirectionTarget::Fine))
                break;

            if (bar.repeatEndCount > 0 && !jumpTaken && pass < bar.repeatEndCount)
            {
                ++pass;
                i = sectionStart;
                viaRepeatBack = true;
                continue;
            }

            const int target = evaluateJumps(i);
            if (target >= 0)
            {
                // The top of the loop resets the section when the target is a repeat start; for any
                // other target the section is the one the target lies in.
                i = target;
                pass = 1;
                sectionStart = sectionStartOf[static_cast<std::size_t>(target)];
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

    // Nearest repeat start at or before each bar (0 when there is none).
    std::vector<int> sectionStartOf;
    // Indexed by a section start: final pass of that section (UNVERIFIED convention).
    std::vector<int> finalPassOfSection;
    std::vector<std::uint16_t> takenJumps; // bit = DirectionJump value, per bar
    int segnoBar = -1;
    int segnoSegnoBar = -1;
    int codaBar = -1;
    int doubleCodaBar = -1;

    bool jumpTaken = false;
    bool fineArmed = false;
    bool codaArmed = false;
    bool doubleCodaArmed = false;

    void prepare()
    {
        const auto n = static_cast<std::size_t>(barCount);
        sectionStartOf.assign(n, 0);
        finalPassOfSection.assign(n, 1);
        takenJumps.assign(n, 0);

        int start = 0;
        for (std::size_t i = 0; i < n; ++i)
        {
            if (bars[i].repeatStart)
                start = static_cast<int>(i);
            sectionStartOf[i] = start;
            auto& finalPass = finalPassOfSection[static_cast<std::size_t>(start)];
            finalPass = std::max({finalPass, bars[i].repeatEndCount, highestMaskPass(bars[i].alternateEndingsMask)});
        }

        segnoBar = findTarget(bars, DirectionTarget::Segno);
        segnoSegnoBar = findTarget(bars, DirectionTarget::SegnoSegno);
        codaBar = findTarget(bars, DirectionTarget::Coda);
        doubleCodaBar = findTarget(bars, DirectionTarget::DoubleCoda);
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
                target = 0;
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
            jumpTaken = true;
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
