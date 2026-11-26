// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "license/LicenseStorage.h"

#include "core/license/ByteCodec.h"

namespace tss::license
{

namespace
{

using namespace core::license;

/** Records are a few hundred bytes; anything much larger is not ours. */
constexpr juce::int64 kMaxSlotBytes = 64 * 1024;
/** A file that exists but cannot be read is retried a few times (antivirus and backup tools lock files briefly). */
constexpr int kReadAttempts = 3;
constexpr int kReadRetryDelayMs = 40;

juce::String purposeOf(const juce::String& base, ProtectionScope scope)
{
    return scope == ProtectionScope::Machine ? base + " machine" : base;
}

const juce::String kTrialPurpose = "TabScoreSync trial v1";
const juce::String kActivationPurpose = "TabScoreSync activation v1";

class FileSlot final : public StorageSlot
{
public:
    FileSlot(juce::File f, ProtectionScope s)
        : file(std::move(f))
        , protection(s)
    {
    }

    SlotData read() const override
    {
        // An empty file counts as no record: a power cut can leave a file truncated to zero bytes, and deleting a
        // record is allowed anyway (it changes nothing, see TrialEvaluator).
        if (!file.exists() || (file.existsAsFile() && file.getSize() == 0))
            return {};
        if (file.isDirectory() || file.getSize() > kMaxSlotBytes)
            return {SlotData::State::Present, {}}; // something that is not a record: damage
        for (int attempt = 0; attempt < kReadAttempts; ++attempt)
        {
            if (attempt > 0)
                juce::Thread::sleep(kReadRetryDelayMs);
            juce::MemoryBlock data;
            if (file.loadFileAsData(data))
                return {SlotData::State::Present, std::move(data)};
        }
        return {SlotData::State::Unreadable, {}};
    }

    bool write(const juce::MemoryBlock& data) override
    {
        if (!file.getParentDirectory().createDirectory())
            return false;
        // replaceWithData writes a temporary file and moves it into place, so a crash never leaves half a record.
        return file.replaceWithData(data.getData(), data.getSize());
    }

    bool erase() override
    {
        return file.deleteFile();
    }

    ProtectionScope scope() const noexcept override
    {
        return protection;
    }

private:
    juce::File file;
    ProtectionScope protection;
};

#if JUCE_WINDOWS
class RegistrySlot final : public StorageSlot
{
public:
    explicit RegistrySlot(juce::String path)
        : valuePath(std::move(path))
    {
    }

    SlotData read() const override
    {
        if (!juce::WindowsRegistry::valueExists(valuePath))
            return {};
        juce::MemoryBlock data;
        constexpr juce::uint32 kRegBinary = 3; // REG_BINARY
        const auto type = juce::WindowsRegistry::getBinaryValue(valuePath, data);
        if (type != kRegBinary || static_cast<juce::int64>(data.getSize()) > kMaxSlotBytes)
            return {SlotData::State::Present, {}};
        return {SlotData::State::Present, std::move(data)};
    }

    bool write(const juce::MemoryBlock& data) override
    {
        return juce::WindowsRegistry::setValue(valuePath, data);
    }

    bool erase() override
    {
        juce::WindowsRegistry::deleteValue(valuePath);
        return !juce::WindowsRegistry::valueExists(valuePath);
    }

private:
    juce::String valuePath;
};
#endif

std::vector<std::uint8_t> toBytes(const juce::MemoryBlock& block)
{
    const auto* data = static_cast<const std::uint8_t*>(block.getData());
    return std::vector<std::uint8_t>(data, data + block.getSize());
}

juce::MemoryBlock toBlock(const std::vector<std::uint8_t>& bytes)
{
    return juce::MemoryBlock(bytes.data(), bytes.size());
}

struct Places
{
    juce::File primary;
    juce::File secondary;
    std::optional<juce::File> machineWide; // readable by every account of the computer (Windows only)
    juce::String registryKey;              // with a trailing backslash; empty on other platforms
};

StorageLayout makeLayout(const Places& places, const juce::String& id, const juce::String& lockName)
{
    StorageLayout layout;
    layout.lockName = lockName;
    layout.trialSlots.push_back(makeFileSlot(places.primary.getChildFile("state-" + id + ".dat")));
    layout.trialSlots.push_back(makeFileSlot(places.secondary.getChildFile("state-" + id + ".dat")));
    layout.activationSlots.push_back(makeFileSlot(places.primary.getChildFile("activation-" + id + ".dat")));

    auto trialRegistry =
        places.registryKey.isNotEmpty() ? makeRegistrySlot(places.registryKey + "State-" + id) : nullptr;
    auto activationRegistry =
        places.registryKey.isNotEmpty() ? makeRegistrySlot(places.registryKey + "Activation-" + id) : nullptr;
    if (trialRegistry)
        layout.trialSlots.push_back(std::move(trialRegistry));
    if (activationRegistry)
        layout.activationSlots.push_back(std::move(activationRegistry));
    else
        layout.activationSlots.push_back(makeFileSlot(places.secondary.getChildFile("activation-" + id + ".dat")));

    if (places.machineWide)
        layout.trialSlots.push_back(
            makeFileSlot(places.machineWide->getChildFile("state-" + id + ".dat"), ProtectionScope::Machine));
    return layout;
}

juce::String idOf(const std::optional<MachineHash>& machine)
{
    if (!machine)
        return "none";
    return juce::String(toHex(std::span(machine->data(), 4)));
}

} // namespace

std::unique_ptr<StorageSlot> makeFileSlot(const juce::File& file, ProtectionScope scope)
{
    return std::make_unique<FileSlot>(file, scope);
}

std::unique_ptr<StorageSlot> makeRegistrySlot([[maybe_unused]] const juce::String& valuePath)
{
#if JUCE_WINDOWS
    return std::make_unique<RegistrySlot>(valuePath);
#else
    return nullptr;
#endif
}

StorageLayout productStorageLayout(const std::optional<MachineHash>& machine)
{
#if TSS_LICENSE_DEV_SERVER
    // A development build (local license server) keeps its records apart, so that testing never touches the trial or
    // the license of the product on the same computer.
    constexpr const char* kFolder = "TabScoreSync-dev";
#else
    constexpr const char* kFolder = "TabScoreSync";
#endif
    Places places;
#if JUCE_WINDOWS
    places.primary = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile(kFolder);
    places.secondary = juce::File::getSpecialLocation(juce::File::windowsLocalAppData).getChildFile(kFolder);
    places.machineWide =
        juce::File::getSpecialLocation(juce::File::commonApplicationDataDirectory).getChildFile(kFolder);
    places.registryKey = juce::String("HKEY_CURRENT_USER\\Software\\Shin-plaster\\") + kFolder + "\\";
#elif JUCE_MAC
    const auto library = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory); // ~/Library
    places.primary = library.getChildFile(juce::String("Application Support/") + kFolder);
    places.secondary = library.getChildFile(juce::String("Caches/") + kFolder);
#else
    places.primary = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile(kFolder);
    places.secondary =
        juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(juce::String(".cache/") + kFolder);
#endif
    return makeLayout(places, idOf(machine), juce::String(kFolder) + "-license-records");
}

StorageLayout storageLayoutForTests(const juce::File& folder, const juce::String& registryKey)
{
    Places places;
    places.primary = folder.getChildFile("primary");
    places.secondary = folder.getChildFile("secondary");
#if JUCE_WINDOWS
    places.machineWide = folder.getChildFile("machine");
    places.registryKey = registryKey;
#else
    juce::ignoreUnused(registryKey);
#endif
    // A fixed id: the tests look for the files by name, and records of other machines are found by the evaluator.
    return makeLayout(places, "test",
                      "TabScoreSync-license-test-" +
                          juce::String::toHexString(juce::Random::getSystemRandom().nextInt64()));
}

LicenseStore::LicenseStore(StorageLayout l)
    : layout(std::move(l))
{
}

std::vector<SlotRead> LicenseStore::readTrialSlots() const
{
    std::vector<SlotRead> reads;
    for (const auto& slot : layout.trialSlots)
    {
        SlotRead read;
        const auto data = slot->read();
        if (data.state == SlotData::State::Missing)
        {
            read.state = SlotState::Missing;
        }
        else if (data.state == SlotData::State::Unreadable)
        {
            read.state = SlotState::Unreadable;
        }
        else
        {
            const auto plain = unprotectData(data.bytes, purposeOf(kTrialPurpose, slot->scope()));
            const auto record = plain ? parseTrialRecord(toBytes(*plain)) : std::nullopt;
            read.state = record ? SlotState::Valid : SlotState::Corrupt;
            if (record)
                read.record = *record;
        }
        reads.push_back(read);
    }
    return reads;
}

int LicenseStore::writeTrialRecord(const TrialRecord& record, const std::vector<SlotRead>& current)
{
    constexpr std::int64_t kRewriteAfterSeconds = 60 * 60;
    const auto plain = toBlock(serializeTrialRecord(record));
    int written = 0;
    for (std::size_t i = 0; i < layout.trialSlots.size(); ++i)
    {
        const auto& slot = layout.trialSlots[i];
        if (i < current.size() && current[i].state == SlotState::Valid)
        {
            const auto& held = current[i].record;
            if (held.machine == record.machine && held.firstRun == record.firstRun && held.flags == record.flags &&
                held.lastSeen <= record.lastSeen && record.lastSeen - held.lastSeen < kRewriteAfterSeconds)
            {
                ++written;
                continue;
            }
        }
        const auto protectedBytes = protectData(plain, purposeOf(kTrialPurpose, slot->scope()), slot->scope());
        if (protectedBytes && slot->write(*protectedBytes))
            ++written;
    }
    return written;
}

LicenseStore::ActivationRead LicenseStore::readActivation() const
{
    ActivationRead result;
    for (const auto& slot : layout.activationSlots)
    {
        const auto data = slot->read();
        if (data.state == SlotData::State::Unreadable)
            result.unreadable = true;
        const auto plain =
            data.state == SlotData::State::Present ? unprotectData(data.bytes, kActivationPurpose) : std::nullopt;
        const auto record = plain ? parseActivationRecord(toBytes(*plain)) : std::nullopt;
        if (!record)
        {
            result.needsRepair = true;
            continue;
        }
        if (!result.record)
            result.record = record;
        else if (!(*result.record == *record))
            result.needsRepair = true;
    }
    // Nothing anywhere is not damage: there is simply no activation.
    if (!result.record)
        result.needsRepair = false;
    return result;
}

bool LicenseStore::writeActivation(const ActivationRecord& record)
{
    const auto protectedBytes = protectData(toBlock(serializeActivationRecord(record)), kActivationPurpose);
    if (!protectedBytes)
        return false;
    bool allWritten = true;
    for (const auto& slot : layout.activationSlots)
        allWritten = slot->write(*protectedBytes) && allWritten;
    return allWritten;
}

bool LicenseStore::eraseActivation()
{
    bool allErased = true;
    for (const auto& slot : layout.activationSlots)
        allErased = slot->erase() && allErased;
    return allErased;
}

} // namespace tss::license
