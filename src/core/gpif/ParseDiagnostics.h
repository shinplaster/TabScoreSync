// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace tss::core
{

/**
 * Collects the warnings of one load. The list has a hard upper bound (kMaxWarnings): ordinary
 * warnings stop early enough to leave room for the aggregated lines that finish() appends, and
 * everything beyond is only counted.
 *
 * Messages are built lazily: warn() takes a callable that is only invoked when there is room, so a
 * hostile file that triggers millions of warnings does not cost millions of string constructions.
 * Plain string literals are accepted as well.
 */
class ParseDiagnostics
{
public:
    static constexpr std::size_t kMaxWarnings = 200;
    static constexpr std::size_t kMaxUnknownNames = 64;
    // Aggregated unknown names + "more unknown" line + "suppressed" line.
    static constexpr std::size_t kAggregateReserve = kMaxUnknownNames + 2;
    static_assert(kAggregateReserve < kMaxWarnings);

    explicit ParseDiagnostics(std::vector<std::string>& sinkToUse)
        : sink(sinkToUse)
    {
    }

    /** Warning with a fixed text. */
    void warn(const char* message)
    {
        if (hasRoom())
            sink.emplace_back(message);
        else
            ++suppressed;
    }

    /** Lazy variant: `make` returns the message and is only called when there is room for it. */
    template<typename Make>
        requires std::is_invocable_r_v<std::string, Make>
    void warn(Make&& make)
    {
        if (hasRoom())
            sink.push_back(make());
        else
            ++suppressed;
    }

    /** Counts a warning that was deliberately not emitted (it shows up in the summary line). */
    void countSuppressed()
    {
        ++suppressed;
    }

    /** Records that an unknown element, property or value was ignored (aggregated by name). */
    void unknown(const char* context, const std::string& name);

    /** Emits the aggregated lines. Call once, at the end. */
    void finish();

private:
    std::vector<std::string>& sink;
    std::map<std::string, int> unknownCounts;
    std::size_t otherUnknown = 0;
    std::size_t suppressed = 0;

    bool hasRoom() const
    {
        return sink.size() + kAggregateReserve < kMaxWarnings;
    }
};

} // namespace tss::core
