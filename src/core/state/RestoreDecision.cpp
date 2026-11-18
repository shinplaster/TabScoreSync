// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/RestoreDecision.h"

namespace tss::core
{

RestoreStart planRestoreStart(RestorePathClass pathClass, bool pathIsEmpty, bool hasEmbeddedCopy) noexcept
{
    if (!pathIsEmpty && pathClass == RestorePathClass::Local)
        return hasEmbeddedCopy ? RestoreStart::LoadFileOrEmbedded : RestoreStart::LoadFile;
    // Network, Rejected or no path: the path is not opened by itself.
    return hasEmbeddedCopy ? RestoreStart::ShowEmbedded : RestoreStart::Clear;
}

RestoreDecision decideAfterFileLoad(LoadError fileError, bool embeddedAvailable) noexcept
{
    if (fileError == LoadError::None)
        return {RestoreChoice::UseFile, RestoreNotice::None};
    if (fileError == LoadError::Cancelled || !embeddedAvailable)
        return {RestoreChoice::ReportFileError, RestoreNotice::None};
    return {RestoreChoice::UseEmbedded,
            fileError == LoadError::FileNotFound ? RestoreNotice::FileNotFound : RestoreNotice::FileUnreadable};
}

} // namespace tss::core
