// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/LicenseInput.h"
#include "core/license/MachineHash.h"

#include <catch2/catch_test_macros.hpp>

using namespace tss::core::license;

TEST_CASE("License input: Polar keys", "[license][input]")
{
    const auto input = classifyLicenseInput("  tss-0d3f2b1c-1f7e-4a2b-9d3c-0e2f1a3b4c5d\n");
    CHECK(input.kind == LicenseInputKind::PolarKey);
    CHECK(input.normalized == "TSS-0D3F2B1C-1F7E-4A2B-9D3C-0E2F1A3B4C5D");

    CHECK(classifyLicenseInput("TSS-0D3F2B1C1F7E4A2B9D3C0E2F1A3B4C5D").kind == LicenseInputKind::Invalid);
    CHECK(classifyLicenseInput("TSS-0D3F2B1C-1F7E-4A2B-9D3C-0E2F1A3B4C5G").kind == LicenseInputKind::Invalid);
    CHECK(classifyLicenseInput("TSS-0D3F2B1C-1F7E-4A2B-9D3C-0E2F1A3B4C5").kind == LicenseInputKind::Invalid);
}

TEST_CASE("License input: issued keys", "[license][input]")
{
    const auto input = classifyLicenseInput("TSSK-ABCDE-FGH1J-KMNPQ-RSTVW");
    CHECK(input.kind == LicenseInputKind::IssuedKey);
    CHECK(input.normalized == "TSSK-ABCDE-FGH1J-KMNPQ-RSTVW");

    // Without dashes, lower case, spaces, and Crockford look-alikes.
    const auto loose = classifyLicenseInput("tssk abcde fghij kmnpq rstvw");
    CHECK(loose.kind == LicenseInputKind::IssuedKey);
    CHECK(loose.normalized == "TSSK-ABCDE-FGH1J-KMNPQ-RSTVW");
    CHECK(classifyLicenseInput("TSSKO0000L1111I2222O3333").normalized == "TSSK-00000-11111-12222-03333");

    CHECK(classifyLicenseInput("TSSK-ABCDE-FGH1J-KMNPQ-RSTV").kind == LicenseInputKind::Invalid);   // 19
    CHECK(classifyLicenseInput("TSSK-ABCDE-FGH1J-KMNPQ-RSTVWX").kind == LicenseInputKind::Invalid); // 21
    CHECK(classifyLicenseInput("TSSK-ABCDE-FGH1J-KMNPQ-RSTVU").kind == LicenseInputKind::Invalid);  // U
}

TEST_CASE("License input: BOOTH order numbers", "[license][input]")
{
    CHECK(classifyLicenseInput("12345678").kind == LicenseInputKind::BoothOrder);
    CHECK(classifyLicenseInput("#00123456").normalized == "00123456");
    CHECK(classifyLicenseInput("1234").kind == LicenseInputKind::Invalid);
    CHECK(classifyLicenseInput("1234567890123456").kind == LicenseInputKind::Invalid);
    CHECK(classifyLicenseInput("1234 5678").kind == LicenseInputKind::Invalid);
    CHECK(classifyLicenseInput("").kind == LicenseInputKind::Invalid);
    CHECK(classifyLicenseInput(std::string(300, '1')).kind == LicenseInputKind::Invalid);
}

TEST_CASE("Machine hash: stable, source-separated, privacy-preserving", "[license][machine]")
{
    const auto a = hashMachineId(MachineIdSource::DeviceId, "abc");
    CHECK(a == hashMachineId(MachineIdSource::DeviceId, "abc"));
    CHECK(a != hashMachineId(MachineIdSource::MachineGuid, "abc"));
    CHECK(a != hashMachineId(MachineIdSource::DeviceId, "abd"));
    // Fixed value: the server and older builds rely on it (SHA-256("TabScoreSync machine v1\ndevice\nabc")[0..16]).
    CHECK(machineHashDisplayText(a) == "7a09-366a-2fe2-b1d9-f9f0-2776-56a2-e850");
}

TEST_CASE("Machine hash: usable device IDs need a real UUID", "[license][machine]")
{
    // Windows form (JUCE): strings and the SMBIOS UUID as 32 hex digits on their own line.
    CHECK(isUsableDeviceId("ASUS\nPRIME\n4C4C4544004A3510804BC4C04F333432\nBoard\n"));
    CHECK_FALSE(isUsableDeviceId("To Be Filled By O.E.M.\nDefault string\n00000000000000000000000000000000\n"));
    CHECK_FALSE(isUsableDeviceId("Vendor\nProduct\nFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF\n"));
    CHECK_FALSE(isUsableDeviceId("Vendor\nProduct\n\n")); // no UUID at all
    CHECK_FALSE(isUsableDeviceId(""));
    // macOS form: IOPlatformUUID with dashes.
    CHECK(isUsableDeviceId("564D4F1A-2B3C-4D5E-8F90-A1B2C3D4E5F6"));
    CHECK_FALSE(isUsableDeviceId("00000000-0000-0000-0000-000000000000"));
}

TEST_CASE("License input: full-width forms of a Japanese input method", "[license][input]")
{
    // "１２３４５６７８" and "＃００１２３"
    CHECK(classifyLicenseInput("\xEF\xBC\x91\xEF\xBC\x92\xEF\xBC\x93\xEF\xBC\x94\xEF\xBC\x95\xEF\xBC\x96\xEF\xBC\x97"
                               "\xEF\xBC\x98")
              .normalized == "12345678");
    CHECK(classifyLicenseInput("\xEF\xBC\x83\xEF\xBC\x90\xEF\xBC\x90\xEF\xBC\x91\xEF\xBC\x92\xEF\xBC\x93").normalized ==
          "00123");
    // "ＴＳＳＫ－" + key with an ideographic space and a long vowel mark as dashes.
    const auto key = classifyLicenseInput("\xEF\xBC\xB4\xEF\xBC\xB3\xEF\xBC\xB3\xEF\xBC\xAB\xEF\xBC\x8D"
                                          "ABCDE\xE3\x80\x80"
                                          "FGH1J\xE3\x83\xBC"
                                          "KMNPQ-RSTVW");
    CHECK(key.kind == LicenseInputKind::IssuedKey);
    CHECK(key.normalized == "TSSK-ABCDE-FGH1J-KMNPQ-RSTVW");
    // Other non-ASCII text stays invalid.
    CHECK(classifyLicenseInput("\xE6\xB3\xA8\xE6\x96\x87 12345678").kind == LicenseInputKind::Invalid);
}

TEST_CASE("Machine hash: firmware placeholder UUIDs are not usable", "[license][machine]")
{
    CHECK_FALSE(isUsableDeviceId("03000200-0400-0500-0006-000700080009"));
    CHECK_FALSE(isUsableDeviceId("00020003000400050006000700080009"));
    CHECK_FALSE(isUsableDeviceId("11111111-1111-1111-1111-111111111111"));
    CHECK_FALSE(isUsableDeviceId("12121212121212121212121212121212"));
    CHECK_FALSE(isUsableDeviceId(std::string(100000, 'a'))); // long hex lines are not UUIDs
    CHECK(isUsableDeviceId("e959855456071ad1aeabd8bbc1a3e572"));
}
