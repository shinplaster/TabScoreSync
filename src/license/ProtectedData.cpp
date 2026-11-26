// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "license/ProtectedData.h"

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
// dpapi.h needs the declarations of windows.h.
#include <dpapi.h>
#endif

namespace tss::license
{

#if JUCE_WINDOWS

namespace
{

/** Owns the output buffer of CryptProtectData / CryptUnprotectData (allocated with LocalAlloc). */
struct LocalBlob
{
    DATA_BLOB blob{0, nullptr};
    ~LocalBlob()
    {
        if (blob.pbData != nullptr)
        {
            SecureZeroMemory(blob.pbData, blob.cbData);
            LocalFree(blob.pbData);
        }
    }
};

DATA_BLOB inputBlob(const juce::MemoryBlock& data)
{
    DATA_BLOB blob;
    blob.cbData = static_cast<DWORD>(data.getSize());
    blob.pbData = static_cast<BYTE*>(const_cast<void*>(data.getData()));
    return blob;
}

/** The size limit keeps DWORD conversions safe; the records are a few hundred bytes. */
constexpr size_t kMaxDataSize = 1 << 20;

} // namespace

bool isProtectionAvailable() noexcept
{
    return true;
}

std::optional<juce::MemoryBlock> protectData(const juce::MemoryBlock& plain, const juce::String& purpose,
                                             ProtectionScope scope)
{
    if (plain.getSize() > kMaxDataSize)
        return std::nullopt;
    const juce::MemoryBlock entropy(purpose.toRawUTF8(), purpose.getNumBytesAsUTF8());
    auto in = inputBlob(plain);
    auto extra = inputBlob(entropy);
    LocalBlob out;
    if (!CryptProtectData(&in, nullptr, &extra, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN |
                              (scope == ProtectionScope::Machine ? CRYPTPROTECT_LOCAL_MACHINE : 0),
                          &out.blob))
        return std::nullopt;
    return juce::MemoryBlock(out.blob.pbData, out.blob.cbData);
}

std::optional<juce::MemoryBlock> unprotectData(const juce::MemoryBlock& protectedBytes, const juce::String& purpose)
{
    if (protectedBytes.getSize() == 0 || protectedBytes.getSize() > kMaxDataSize)
        return std::nullopt;
    const juce::MemoryBlock entropy(purpose.toRawUTF8(), purpose.getNumBytesAsUTF8());
    auto in = inputBlob(protectedBytes);
    auto extra = inputBlob(entropy);
    LocalBlob out;
    if (!CryptUnprotectData(&in, nullptr, &extra, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out.blob))
        return std::nullopt;
    return juce::MemoryBlock(out.blob.pbData, out.blob.cbData);
}

#else

// TODO(5c): use the Keychain on macOS. Until then the records are stored as they are (see the header).
bool isProtectionAvailable() noexcept
{
    return false;
}

std::optional<juce::MemoryBlock> protectData(const juce::MemoryBlock& plain, const juce::String&, ProtectionScope)
{
    return plain;
}

std::optional<juce::MemoryBlock> unprotectData(const juce::MemoryBlock& protectedBytes, const juce::String&)
{
    if (protectedBytes.getSize() == 0)
        return std::nullopt;
    return protectedBytes;
}

#endif

} // namespace tss::license
