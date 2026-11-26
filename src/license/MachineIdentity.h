// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/license/MachineHash.h"

#include <optional>

namespace tss::license
{

struct MachineIdentity
{
    core::license::MachineHash hash{};
    core::license::MachineIdSource source = core::license::MachineIdSource::DeviceId;
};

/**
 * The identity of this computer: the hash of JUCE's device ID (SMBIOS on Windows, IOPlatformUUID on macOS); when that
 * holds no usable UUID, the hash of Windows' MachineGuid. Computed once per process. std::nullopt when neither is
 * available: the app then cannot be activated and stays in the limited mode once the trial is over.
 */
std::optional<MachineIdentity> currentMachineIdentity();

} // namespace tss::license
