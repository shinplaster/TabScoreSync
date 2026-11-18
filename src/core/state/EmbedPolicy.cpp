// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/EmbedPolicy.h"

namespace tss::core
{

bool shouldAdoptLoadedFile(ScoreRequestKind kind) noexcept
{
    return kind == ScoreRequestKind::UserOpen;
}

bool shouldAdoptOnEmbedToggledOn(bool scoreIsFromFile, bool hasFileBytes) noexcept
{
    return scoreIsFromFile && hasFileBytes;
}

SaveOffer decideSaveOffer(ScoreRequestKind kind, bool scoreIsFromFile, bool embedEnabled, bool hasFileBytes,
                          const juce::String& fileSha256, const juce::String& embeddedSha256) noexcept
{
    try
    {
        if (kind == ScoreRequestKind::UserOpen || !scoreIsFromFile || !embedEnabled || !hasFileBytes ||
            fileSha256.isEmpty())
            return SaveOffer::None;
        if (embeddedSha256.isEmpty())
            return SaveOffer::NotSavedYet;
        return fileSha256.equalsIgnoreCase(embeddedSha256) ? SaveOffer::None : SaveOffer::FileChanged;
    }
    catch (...)
    {
        return SaveOffer::None;
    }
}

} // namespace tss::core
