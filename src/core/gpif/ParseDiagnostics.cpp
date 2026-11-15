// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/gpif/ParseDiagnostics.h"

#include "core/gpif/Utf8Text.h"

namespace tss::core
{

void ParseDiagnostics::unknown(const char* context, const std::string& name)
{
    std::string key = std::string(context) + " '" + previewForMessage(name, 48) + "'";
    const auto it = unknownCounts.find(key);
    if (it != unknownCounts.end())
        ++it->second;
    else if (unknownCounts.size() < kMaxUnknownNames)
        unknownCounts.emplace(std::move(key), 1);
    else
        ++otherUnknown;
}

void ParseDiagnostics::finish()
{
    for (const auto& [key, count] : unknownCounts)
        sink.push_back("Ignored unknown " + key + " (" + std::to_string(count) + " occurrence(s))");
    if (otherUnknown > 0)
        sink.push_back("Ignored " + std::to_string(otherUnknown) + " more unknown names");
    if (suppressed > 0)
        sink.push_back(std::to_string(suppressed) + " further warnings were suppressed");
}

} // namespace tss::core
