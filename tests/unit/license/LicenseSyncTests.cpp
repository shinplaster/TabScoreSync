// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "LicenseTestKeys.h"
#include "LicenseTestStorage.h"

#include "core/license/ByteCodec.h"
#include "license/LicenseClient.h"
#include "license/LicenseSync.h"

#include <catch2/catch_test_macros.hpp>

#include <deque>
#include <limits>

using namespace tss::core::license;
using namespace tss::license;
using namespace tss::test::license;

namespace
{

constexpr std::int64_t kT0 = 1'795'000'000;
constexpr std::int64_t kDay = kSecondsPerDay;

/** Records the requests and answers each with the next queued reply (Unavailable when the queue is empty). */
class FakeTransport final : public LicenseTransport
{
public:
    struct Request
    {
        juce::String path;
        juce::var body;
    };
    std::vector<Request> requests;
    std::deque<ServerReply> replies;

    ServerReply post(const juce::String& path, const juce::var& body) override
    {
        requests.push_back({path, body});
        if (replies.empty())
            return {};
        auto reply = replies.front();
        replies.pop_front();
        return reply;
    }

    void ok(std::initializer_list<std::pair<const char*, juce::String>> fields)
    {
        auto object = std::make_unique<juce::DynamicObject>();
        object->setProperty("ok", true);
        for (const auto& [name, value] : fields)
            object->setProperty(name, value);
        replies.push_back({ServerReply::Kind::Ok, {}, juce::var(object.release())});
    }
    void refused(const char* code)
    {
        replies.push_back({ServerReply::Kind::Refused, code, {}});
    }
};

juce::String machineHex()
{
    return toHex(machineA());
}

} // namespace

TEST_CASE("License sync: the trial is checked with the server at every start during the trial", "[license][sync]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    FakeTransport transport;
    LicenseSync sync(manager, transport, [&] { return clock; });

    // First start: the server has seen this computer before (a reinstalled Windows): its first day wins.
    transport.ok({{"token", signTrial({machineA(), kT0 - 20 * kDay, kT0})}});
    const auto first = sync.startup();
    REQUIRE(transport.requests.size() == 1);
    CHECK(transport.requests[0].path == "/v1/trial");
    CHECK(transport.requests[0].body.getProperty("machine", {}).toString() == machineHex());
    CHECK(first.mode == LicenseMode::Limited);

    // After the trial no more checks.
    clock += kDay;
    sync.startup();
    CHECK(transport.requests.size() == 1);
}

TEST_CASE("License sync: restoring old records and setting the clock back is caught online", "[license][sync]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    FakeTransport transport;
    LicenseSync sync(manager, transport, [&] { return clock; });
    transport.ok({{"token", signTrial({machineA(), kT0, kT0})}});
    CHECK(sync.startup().mode == LicenseMode::Trial);

    // Day 1 backup of every place.
    std::vector<std::optional<juce::MemoryBlock>> backup;
    for (const auto& s : storage.trial)
        backup.push_back(s->bytes);
    for (const auto& s : storage.activation)
        backup.push_back(s->bytes);

    // 30 days later the trial is over; the user restores the backup and sets the clock back to day 2.
    clock = kT0 + 30 * kDay;
    CHECK(sync.startup().mode == LicenseMode::Limited);
    std::size_t i = 0;
    for (auto& s : storage.trial)
        s->bytes = backup[i++];
    for (auto& s : storage.activation)
        s->bytes = backup[i++];
    clock = kT0 + kDay;

    // Offline the trial would be back (the accepted limit); online the server's clock catches it.
    transport.ok({{"token", signTrial({machineA(), kT0, kT0 + 30 * kDay + 60})}});
    const auto status = sync.startup();
    CHECK(status.mode == LicenseMode::Limited);
    CHECK(status.trial.status == TrialStatus::ClockSetBack);
}

TEST_CASE("License sync: an unreachable server changes nothing", "[license][sync]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    FakeTransport transport; // every request Unavailable
    LicenseSync sync(manager, transport, [&] { return clock; });
    const auto status = sync.startup();
    CHECK(status.mode == LicenseMode::Trial);
    CHECK(status.trial.daysLeft == 14);
}

TEST_CASE("License sync: activation with a key, an order number and an offline token", "[license][sync]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    FakeTransport transport;
    LicenseSync sync(manager, transport, [&] { return clock; });
    manager.evaluate();

    SECTION("a Polar key")
    {
        transport.ok({{"token", signLicense(sampleLicense())}, {"label", "Polar ****-E304DA"}});
        const auto result = sync.activate("tss-0d3f2b1c-1f7e-4a2b-9d3c-0e2f1a3b4c5d");
        CHECK(result.error == LicenseSync::ActionError::None);
        CHECK(result.status.mode == LicenseMode::Licensed);
        REQUIRE(transport.requests.size() == 1);
        CHECK(transport.requests[0].path == "/v1/activate");
        CHECK(transport.requests[0].body.getProperty("credential", {}).toString() ==
              "TSS-0D3F2B1C-1F7E-4A2B-9D3C-0E2F1A3B4C5D");
        CHECK(manager.activation()->credentialKind == LicenseInputKind::PolarKey);
    }
    SECTION("refusals of the server")
    {
        transport.refused("not_found");
        auto result = sync.activate("12345678");
        CHECK(result.error == LicenseSync::ActionError::NotFound);
        CHECK(result.kind == LicenseInputKind::BoothOrder);
        transport.refused("limit_reached");
        CHECK(sync.activate("12345678").error == LicenseSync::ActionError::LimitReached);
        transport.refused("rate_limited");
        CHECK(sync.activate("12345678").error == LicenseSync::ActionError::RateLimited);
        CHECK(sync.activate("12345678").error == LicenseSync::ActionError::Unavailable); // no reply queued
        CHECK(sync.activate("hello").error == LicenseSync::ActionError::InvalidInput);
        CHECK(transport.requests.size() == 4); // nothing sent for invalid input
        CHECK(manager.status().mode == LicenseMode::Trial);
    }
    SECTION("a token from the server for another computer is rejected")
    {
        auto other = sampleLicense();
        other.machine = machineB();
        transport.ok({{"token", signLicense(other)}});
        CHECK(sync.activate("12345678").error == LicenseSync::ActionError::Rejected);
    }
    SECTION("an offline token is verified locally")
    {
        auto offline = sampleLicense();
        offline.source = LicenseSource::Offline;
        const auto result = sync.activate("\n" + signLicense(offline) + "\n");
        CHECK(result.error == LicenseSync::ActionError::None);
        CHECK(result.status.mode == LicenseMode::Licensed);
        CHECK(transport.requests.empty());
        CHECK(sync.activate(signLicense(offline, otherSeed())).error == LicenseSync::ActionError::Rejected);
    }
}

TEST_CASE("License sync: the license is re-checked every 30 days", "[license][sync]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    FakeTransport transport;
    LicenseSync sync(manager, transport, [&] { return clock; });
    manager.evaluate();
    transport.ok({{"token", signLicense(sampleBoothLicense())}});
    REQUIRE(sync.activate("12345678").error == LicenseSync::ActionError::None);
    transport.requests.clear();

    clock += 29 * kDay;
    CHECK(sync.startup().mode == LicenseMode::Licensed);
    CHECK(transport.requests.empty());

    SECTION("still active: a fresh token")
    {
        clock += 2 * kDay;
        auto fresh = sampleBoothLicense();
        fresh.issuedAt = clock;
        transport.ok({{"status", "active"}, {"token", signLicense(fresh)}});
        CHECK(sync.startup().mode == LicenseMode::Licensed);
        REQUIRE(transport.requests.size() == 1);
        CHECK(transport.requests[0].path == "/v1/refresh");
        CHECK(manager.activation()->lastRefresh == clock);
        // Not again until another 30 days have passed.
        sync.startup();
        CHECK(transport.requests.size() == 1);
    }
    SECTION("refunded or removed: back to the trial state")
    {
        clock += 2 * kDay;
        transport.ok({{"status", "inactive"}, {"reason", "not_found"}});
        CHECK(sync.startup().mode == LicenseMode::Limited);
        CHECK(manager.activation().value_or(ActivationRecord{}).licenseToken.empty());
    }
    SECTION("server unreachable: kept")
    {
        clock += 200 * kDay;
        CHECK(sync.startup().mode == LicenseMode::Licensed);
    }
}

TEST_CASE("License sync: deactivation", "[license][sync]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    FakeTransport transport;
    LicenseSync sync(manager, transport, [&] { return clock; });
    manager.evaluate();
    transport.ok({{"token", signLicense(sampleBoothLicense())}});
    REQUIRE(sync.activate("12345678").error == LicenseSync::ActionError::None);

    // Unreachable: the license stays (the computer still counts on the server).
    CHECK(sync.deactivate().error == LicenseSync::ActionError::Unavailable);
    CHECK(manager.status().mode == LicenseMode::Licensed);

    transport.ok({});
    const auto result = sync.deactivate();
    CHECK(result.error == LicenseSync::ActionError::None);
    CHECK(result.status.mode == LicenseMode::Trial);
    CHECK(transport.requests.back().path == "/v1/deactivate");
    CHECK(transport.requests.back().body.getProperty("credential", {}).toString() == "12345678");
}

TEST_CASE("Server replies are parsed strictly", "[license][sync]")
{
    CHECK(parseServerReply(200, R"({"ok":true,"token":"x"})").kind == ServerReply::Kind::Ok);
    const auto refused = parseServerReply(409, R"({"ok":false,"error":"limit_reached"})");
    CHECK(refused.kind == ServerReply::Kind::Refused);
    CHECK(refused.error == "limit_reached");
    CHECK(parseServerReply(503, R"({"ok":false,"error":"unavailable"})").kind == ServerReply::Kind::Unavailable);
    CHECK(parseServerReply(200, R"({"ok":false})").kind == ServerReply::Kind::Unavailable);
    CHECK(parseServerReply(200, "<html>captive portal</html>").kind == ServerReply::Kind::Unavailable);
    CHECK(parseServerReply(404, "").kind == ServerReply::Kind::Unavailable);
}

TEST_CASE("License sync: only a definite inactive removes the license", "[license][sync]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    FakeTransport transport;
    LicenseSync sync(manager, transport, [&] { return clock; });
    manager.evaluate();
    transport.ok({{"token", signLicense(sampleBoothLicense())}});
    REQUIRE(sync.activate("12345678").error == LicenseSync::ActionError::None);

    clock += 31 * kDay;
    transport.refused("rate_limited");
    CHECK(sync.startup().mode == LicenseMode::Licensed);
    transport.ok({}); // no status at all
    CHECK(sync.startup().mode == LicenseMode::Licensed);
    transport.ok({{"status", "something new"}});
    CHECK(sync.startup().mode == LicenseMode::Licensed);

    // "active" with a token that does not verify: the license stays, and the check is tried again at the next start
    // (nothing says it was done: the signed issue time of the stored token is what counts).
    auto other = sampleLicense();
    other.machine = machineB();
    transport.ok({{"status", "active"}, {"token", signLicense(other)}});
    CHECK(sync.startup().mode == LicenseMode::Licensed);
    const auto requests = transport.requests.size();
    transport.ok({{"status", "active"}, {"token", signLicense(other)}});
    sync.startup();
    CHECK(transport.requests.size() == requests + 1);

    // A good answer carries a new issue time: not due again until another 30 days have passed.
    auto fresh = sampleBoothLicense();
    fresh.issuedAt = clock;
    transport.ok({{"status", "active"}, {"token", signLicense(fresh)}});
    CHECK(sync.startup().mode == LicenseMode::Licensed);
    CHECK(transport.requests.size() == requests + 2);
    sync.startup();
    CHECK(transport.requests.size() == requests + 2);

    // A clock that is set back by more than a day, so that the signed issue time lies in its future: checked again.
    clock -= 10 * kDay;
    fresh.issuedAt = clock;
    transport.ok({{"status", "active"}, {"token", signLicense(fresh)}});
    sync.startup();
    CHECK(transport.requests.size() == requests + 3);
}

TEST_CASE("License sync: an offline activation is never checked online", "[license][sync]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    FakeTransport transport;
    LicenseSync sync(manager, transport, [&] { return clock; });
    manager.evaluate();
    auto offline = sampleLicense();
    offline.source = LicenseSource::Offline;
    // Pasted from an email that wrapped it over several lines.
    auto token = signLicense(offline);
    token.insert(60, "\r\n  ");
    token.insert(130, " \n");
    REQUIRE(sync.activate(token).error == LicenseSync::ActionError::None);
    clock += 400 * kDay;
    CHECK(sync.startup().mode == LicenseMode::Licensed);
    CHECK(transport.requests.empty());
    CHECK(sync.deactivate().error == LicenseSync::ActionError::None);
    CHECK(transport.requests.empty()); // removed here only
    CHECK(manager.status().mode == LicenseMode::Limited);
}

TEST_CASE("License sync: a trial token for another computer is ignored", "[license][sync]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    FakeTransport transport;
    LicenseSync sync(manager, transport, [&] { return clock; });
    transport.ok({{"token", signTrial({machineB(), kT0 - 100 * kDay, kT0})}});
    const auto status = sync.startup();
    CHECK(status.mode == LicenseMode::Trial);
    CHECK(status.trial.daysLeft == 14);
    CHECK(parseServerReply(302, R"({"ok":true})").kind == ServerReply::Kind::Unavailable);
}

namespace
{

/** Writes an activation record straight into the fake storage, as a record that was rebuilt or came from an old build. */
void writeRecord(FakeStorage& storage, std::int64_t* clock, const ActivationRecord& record)
{
    LicenseStore store(storage.environment(clock).storage);
    REQUIRE(store.writeActivation(record));
}

ActivationRecord serverRecord(LicenseSource source, LicenseInputKind kind, const char* credential,
                              std::int64_t lastRefresh, std::int64_t issuedAt = kT0)
{
    auto claims = sampleLicense();
    claims.source = source;
    claims.issuedAt = issuedAt;
    ActivationRecord record;
    record.licenseToken = signLicense(claims);
    record.credentialKind = kind;
    record.credential = credential;
    record.lastRefresh = lastRefresh;
    return record;
}

} // namespace

TEST_CASE("License sync: a pasted token is accepted only when it is an offline one", "[license][sync][security]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    FakeTransport transport;
    LicenseSync sync(manager, transport, [&] { return clock; });
    manager.evaluate();

    // A token that the server issued for a key (what the app itself gets from /v1/activate): refused, nothing stored.
    for (const auto source : {LicenseSource::Polar, LicenseSource::BoothOrder, LicenseSource::IssuedKey})
    {
        auto claims = sampleLicense();
        claims.source = source;
        const auto result = sync.activate(signLicense(claims));
        CHECK(result.error == LicenseSync::ActionError::NotOfflineToken);
        CHECK(result.status.mode == LicenseMode::Trial);
        CHECK_FALSE(manager.activation().has_value());
    }
    CHECK(transport.requests.empty());

    // The same tokens are fine when they come with the credential that obtained them (the server path).
    transport.ok({{"token", signLicense(sampleBoothLicense())}});
    CHECK(sync.activate("12345678").error == LicenseSync::ActionError::None);
    CHECK(manager.status().mode == LicenseMode::Licensed);

    // The manager enforces it too, whatever the caller passes.
    auto polar = sampleLicense();
    CHECK(manager.removeLicense());
    CHECK(manager.storeLicense(signLicense(polar), LicenseInput{}) == LicenseManager::StoreResult::NeedsCredential);
    CHECK(manager.status().mode != LicenseMode::Licensed);
    auto offline = sampleLicense();
    offline.source = LicenseSource::Offline;
    CHECK(manager.storeLicense(signLicense(offline), LicenseInput{}) == LicenseManager::StoreResult::Stored);
}

TEST_CASE("License sync: a stored token of the server without a credential is no license", "[license][sync][security]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    // What the earlier paste path stored: a Polar token with no credential, so that it was never re-checked.
    writeRecord(storage, &clock, serverRecord(LicenseSource::Polar, LicenseInputKind::Invalid, "", kT0));

    LicenseManager manager(storage.environment(&clock));
    FakeTransport transport;
    LicenseSync sync(manager, transport, [&] { return clock; });
    CHECK(manager.evaluate().mode == LicenseMode::Trial); // treated as no license at all
    clock += 400 * kDay;
    const auto status = sync.startup();
    CHECK(status.mode == LicenseMode::Limited);
    CHECK_FALSE(status.license.has_value());
    for (const auto& request : transport.requests)
        CHECK(request.path != "/v1/refresh"); // nothing to re-check with

    // A credential kind without the credential itself is not usable either.
    writeRecord(storage, &clock, serverRecord(LicenseSource::BoothOrder, LicenseInputKind::BoothOrder, "", clock));
    CHECK(manager.evaluate().mode == LicenseMode::Limited);
}

namespace
{

constexpr const char* kPolarKey = "TSS-0D3F2B1C-1F7E-4A2B-9D3C-0E2F1A3B4C5D";
constexpr const char* kIssuedKey = "TSSK-AB12C-D34EF-56GH7-8JK90";

} // namespace

TEST_CASE("License sync: the signed source decides whether a license is re-checked", "[license][sync][security]")
{
    SECTION("a token of the server is due at 30 days after its issue time whatever else the record says")
    {
        FakeStorage storage;
        std::int64_t clock = kT0;
        writeRecord(storage, &clock, serverRecord(LicenseSource::IssuedKey, LicenseInputKind::IssuedKey, kIssuedKey, kT0));
        LicenseManager manager(storage.environment(&clock));
        FakeTransport transport;
        LicenseSync sync(manager, transport, [&] { return clock; });
        manager.evaluate();
        CHECK(sync.startup().mode == LicenseMode::Licensed);
        CHECK(transport.requests.empty());
        clock += 30 * kDay;
        transport.ok({{"status", "inactive"}});
        CHECK(sync.startup().mode != LicenseMode::Licensed);
        REQUIRE(transport.requests.size() == 1);
        CHECK(transport.requests[0].path == "/v1/refresh");
        CHECK(transport.requests[0].body.getProperty("credential", {}).toString() == kIssuedKey);
    }
    SECTION("an offline token is never re-checked, even in a record that has a credential")
    {
        FakeStorage storage;
        std::int64_t clock = kT0;
        writeRecord(storage, &clock, serverRecord(LicenseSource::Offline, LicenseInputKind::PolarKey, kPolarKey, kT0));
        LicenseManager manager(storage.environment(&clock));
        FakeTransport transport;
        LicenseSync sync(manager, transport, [&] { return clock; });
        manager.evaluate();
        clock += 400 * kDay;
        CHECK(sync.startup().mode == LicenseMode::Licensed);
        CHECK(transport.requests.empty());
    }
}

TEST_CASE("License sync: re-creating the activation record does not postpone the re-check", "[license][sync][security]")
{
    // The token was issued 400 days ago. The unsigned fields of the record claim a check just now, or a time that no
    // clock reached: none of it counts, the signed issue time does.
    for (const std::int64_t lastRefresh : {kT0, std::int64_t{0}, kT0 + 1000 * kDay, kMaxTimestamp})
    {
        CAPTURE(lastRefresh);
        FakeStorage storage;
        std::int64_t clock = kT0;
        writeRecord(storage, &clock,
                    serverRecord(LicenseSource::Polar, LicenseInputKind::PolarKey, kPolarKey, lastRefresh,
                                 kT0 - 400 * kDay));
        LicenseManager manager(storage.environment(&clock));
        FakeTransport transport;
        LicenseSync sync(manager, transport, [&] { return clock; });
        transport.ok({{"status", "inactive"}});
        sync.startup();
        REQUIRE(transport.requests.size() == 1);
        CHECK(transport.requests[0].path == "/v1/refresh");
        CHECK(transport.requests[0].body.getProperty("credential", {}).toString() == kPolarKey);
    }

    // A token issued in the future of the clock (the clock was set back) is checked again as well.
    {
        FakeStorage storage;
        std::int64_t clock = kT0;
        writeRecord(storage, &clock,
                    serverRecord(LicenseSource::BoothOrder, LicenseInputKind::BoothOrder, "12345678", kT0,
                                 kT0 + 5 * kDay));
        LicenseManager manager(storage.environment(&clock));
        FakeTransport transport;
        LicenseSync sync(manager, transport, [&] { return clock; });
        transport.ok({{"status", "inactive"}});
        sync.startup();
        CHECK(transport.requests.size() == 1);
    }
}

TEST_CASE("License sync: a made-up credential cannot keep a license alive", "[license][sync][security]")
{
    // The server answers a credential of the wrong form with 400 invalid_request, which the app ignores: such a record
    // must not count as something that can be re-checked.
    const std::pair<LicenseInputKind, const char*> fakes[] = {
        {LicenseInputKind::PolarKey, "x"},
        {LicenseInputKind::BoothOrder, "hello"},
        {LicenseInputKind::BoothOrder, kPolarKey},
        {LicenseInputKind::PolarKey, "12345678"},
        {LicenseInputKind::IssuedKey, "TSSK-X"},
        {LicenseInputKind::BoothOrder, "#12345678"},
    };
    for (const auto& [kind, credential] : fakes)
    {
        CAPTURE(credential);
        FakeStorage storage;
        std::int64_t clock = kT0;
        writeRecord(storage, &clock,
                    serverRecord(LicenseSource::Polar, kind, credential, kT0, kT0 - 400 * kDay));
        LicenseManager manager(storage.environment(&clock));
        FakeTransport transport;
        LicenseSync sync(manager, transport, [&] { return clock; });
        const auto status = sync.startup();
        CHECK(status.mode == LicenseMode::Trial);
        CHECK_FALSE(status.license.has_value());
        CHECK(transport.requests.size() == 1); // only the trial check
        CHECK(transport.requests[0].path == "/v1/trial");
    }
}

TEST_CASE("License sync: a refresh that answers inactive removes the license and keeps the trial start",
          "[license][sync]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    FakeTransport transport;
    LicenseSync sync(manager, transport, [&] { return clock; });
    transport.ok({{"token", signTrial({machineA(), kT0, kT0})}}); // the trial check of the first start
    sync.startup();
    transport.ok({{"token", signLicense(sampleBoothLicense())}});
    REQUIRE(sync.activate("12345678").error == LicenseSync::ActionError::None);
    REQUIRE(manager.status().mode == LicenseMode::Licensed);
    transport.requests.clear();

    clock += 31 * kDay;
    transport.ok({{"status", "inactive"}, {"reason", "refunded"}});
    const auto status = sync.startup();
    REQUIRE(transport.requests.size() == 1);
    CHECK(transport.requests[0].path == "/v1/refresh");
    CHECK(transport.requests[0].body.getProperty("credential", {}).toString() == "12345678");
    CHECK(status.mode == LicenseMode::Limited);
    CHECK_FALSE(status.license.has_value());
    const auto record = manager.activation();
    REQUIRE(record.has_value());
    CHECK(record->licenseToken.empty());
    CHECK(record->credential.empty());
    CHECK_FALSE(record->trialToken.empty()); // the server's first day stays: removing a license gives no new trial

    // Nothing more to re-check.
    sync.startup();
    CHECK(transport.requests.size() == 1);
}

// ---------------------------------------------------------------------------------------------------------------------
// A clock that was far ahead at the first run (ClockSetBack) is corrected with the server's time.
// ---------------------------------------------------------------------------------------------------------------------

namespace
{

constexpr std::int64_t kAhead = 100 * kDay;

/** Runs the first start with a clock that is kAhead too far ahead and the server out of reach; then the clock is fixed. */
void firstRunAhead(FakeStorage& storage, std::int64_t& clock)
{
    clock = kT0 + kAhead;
    LicenseManager manager(storage.environment(&clock));
    FakeTransport transport; // unreachable
    LicenseSync sync(manager, transport, [&] { return clock; });
    REQUIRE(sync.startup().mode == LicenseMode::Trial);
    clock = kT0 + 2 * kDay; // the user fixes the date
}

std::vector<std::optional<juce::MemoryBlock>> snapshotOf(const FakeStorage& storage)
{
    std::vector<std::optional<juce::MemoryBlock>> bytes;
    for (const auto& s : storage.trial)
        bytes.push_back(s->bytes);
    for (const auto& s : storage.activation)
        bytes.push_back(s->bytes);
    return bytes;
}

} // namespace

TEST_CASE("License sync: a clock that was far ahead at the first run is corrected by the server", "[license][sync][q6]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    firstRunAhead(storage, clock);

    SECTION("offline: still limited, nothing is written, and the next start asks again")
    {
        LicenseManager manager(storage.environment(&clock));
        FakeTransport transport; // unreachable
        LicenseSync sync(manager, transport, [&] { return clock; });
        const auto before = snapshotOf(storage);
        const auto status = sync.startup();
        CHECK(status.mode == LicenseMode::Limited);
        CHECK(status.trial.status == TrialStatus::ClockSetBack);
        REQUIRE(transport.requests.size() == 1);
        CHECK(transport.requests[0].path == "/v1/trial");
        CHECK(snapshotOf(storage) == before);

        // The next start (a new process) asks again; with the server it is corrected.
        LicenseManager second(storage.environment(&clock));
        FakeTransport online;
        LicenseSync secondSync(second, online, [&] { return clock; });
        online.ok({{"token", signTrial({machineA(), kT0, clock})}});
        const auto fixed = secondSync.startup();
        CHECK(online.requests.size() == 1);
        CHECK(fixed.mode == LicenseMode::Trial);
        CHECK(fixed.trial.trialStart == kT0);
        CHECK(fixed.trial.daysLeft == 12);
    }
    SECTION("the server answers: the trial is back, with the server's start, and the records are corrected")
    {
        LicenseManager manager(storage.environment(&clock));
        FakeTransport transport;
        LicenseSync sync(manager, transport, [&] { return clock; });
        transport.ok({{"token", signTrial({machineA(), kT0, clock})}});
        const auto status = sync.startup();
        REQUIRE(transport.requests.size() == 1);
        CHECK(transport.requests[0].path == "/v1/trial");
        CHECK(status.mode == LicenseMode::Trial);
        CHECK(status.trial.status == TrialStatus::Active);
        CHECK(status.trial.trialStart == kT0);

        // The corrected records are on disk: the next process needs no server (and sends nothing for an active trial
        // that the server pinned: it does ask, as for any trial, but an unreachable server changes nothing).
        LicenseManager again(storage.environment(&clock));
        const auto local = again.evaluate();
        CHECK(local.mode == LicenseMode::Trial);
        CHECK(local.trial.trialStart == kT0);
        CHECK(local.trial.daysLeft == 12);
        CHECK(local.trial.recordToWrite.lastSeen == clock);
    }
    SECTION("the server answers with a start of today: the trial starts today")
    {
        LicenseManager manager(storage.environment(&clock));
        FakeTransport transport;
        LicenseSync sync(manager, transport, [&] { return clock; });
        transport.ok({{"token", signTrial({machineA(), clock, clock})}});
        const auto status = sync.startup();
        CHECK(status.mode == LicenseMode::Trial);
        CHECK(status.trial.trialStart == clock);
        CHECK(status.trial.daysLeft == 14);
    }
    SECTION("the clock that was ahead was used for 14 days offline: fixing it does not give a new trial")
    {
        // The wrong clock ran the 14 days (a year ahead, no server). The server's first day (today, after the fix) must
        // not start a new 14 days: the days that were used still count.
        clock = kT0 + kAhead + 14 * kDay;
        {
            LicenseManager manager(storage.environment(&clock));
            FakeTransport transport; // unreachable
            LicenseSync sync(manager, transport, [&] { return clock; });
            CHECK(sync.startup().trial.status == TrialStatus::Expired);
        }
        clock = kT0 + 2 * kDay; // the user fixes the date and starts online
        LicenseManager manager(storage.environment(&clock));
        FakeTransport transport;
        LicenseSync sync(manager, transport, [&] { return clock; });
        transport.ok({{"token", signTrial({machineA(), clock, clock})}});
        const auto status = sync.startup();
        CHECK(status.mode == LicenseMode::Limited);
        CHECK(status.trial.status == TrialStatus::Expired);
        CHECK(status.trial.trialStart == clock - 14 * kDay);

        // The corrected records are on disk: the next start is still over, with or without the server.
        LicenseManager again(storage.environment(&clock));
        CHECK(again.evaluate().trial.status == TrialStatus::Expired);
    }
    SECTION("the clock that was ahead was used for 5 days offline: 9 days are left after the fix")
    {
        clock = kT0 + kAhead + 5 * kDay;
        {
            LicenseManager manager(storage.environment(&clock));
            FakeTransport transport; // unreachable
            LicenseSync sync(manager, transport, [&] { return clock; });
            CHECK(sync.startup().mode == LicenseMode::Trial);
        }
        clock = kT0 + 2 * kDay;
        LicenseManager manager(storage.environment(&clock));
        FakeTransport transport;
        LicenseSync sync(manager, transport, [&] { return clock; });
        transport.ok({{"token", signTrial({machineA(), clock, clock})}});
        const auto status = sync.startup();
        CHECK(status.mode == LicenseMode::Trial);
        CHECK(status.trial.daysLeft == 9);
        CHECK(status.trial.trialStart == clock - 5 * kDay);
    }
    SECTION("a stale answer of the server (an old token) does not correct the clock")
    {
        LicenseManager manager(storage.environment(&clock));
        FakeTransport transport;
        LicenseSync sync(manager, transport, [&] { return clock; });
        transport.ok({{"token", signTrial({machineA(), kT0, clock - 5 * kDay})}});
        const auto status = sync.startup();
        CHECK(status.mode == LicenseMode::Limited);
        CHECK(status.trial.status == TrialStatus::ClockSetBack);
    }
    SECTION("a token that is stored on this computer is not a confirmation either")
    {
        // The server pinned the start at the first run (online), with the real time of that day.
        FakeStorage online;
        std::int64_t t = kT0 + kAhead;
        {
            LicenseManager manager(online.environment(&t));
            FakeTransport transport;
            LicenseSync sync(manager, transport, [&] { return t; });
            transport.ok({{"token", signTrial({machineA(), kT0, kT0})}});
            sync.startup(); // limited at once: the server's real start is long before this clock
        }
        // The date is fixed to a day within the tolerance of that stored token's issue time: the token is the same old
        // answer, not news from the server. Without an answer now it stays limited.
        t = kT0 + kDay / 2;
        LicenseManager manager(online.environment(&t));
        FakeTransport transport; // unreachable
        LicenseSync sync(manager, transport, [&] { return t; });
        const auto status = sync.startup();
        CHECK(status.mode == LicenseMode::Limited);
        CHECK(status.trial.status == TrialStatus::ClockSetBack);
        CHECK(transport.requests.size() == 1);
    }
}

TEST_CASE("License sync: the server's time does not rescue a clock that was set back on purpose", "[license][sync][q6]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    FakeTransport transport;
    LicenseSync sync(manager, transport, [&] { return clock; });
    transport.ok({{"token", signTrial({machineA(), kT0, kT0})}});
    CHECK(sync.startup().mode == LicenseMode::Trial);
    const auto backup = snapshotOf(storage);

    // 30 days later the trial is over; the old records come back and the clock is set to day 2. The server's real time
    // (day 30) does not agree with that clock: no correction, and the request is made all the same.
    clock = kT0 + 30 * kDay;
    CHECK(sync.startup().mode == LicenseMode::Limited);
    for (std::size_t i = 0; i < storage.trial.size(); ++i)
        storage.trial[i]->bytes = backup[i];
    for (std::size_t i = 0; i < storage.activation.size(); ++i)
        storage.activation[i]->bytes = backup[storage.trial.size() + i];
    clock = kT0 + 2 * kDay;
    transport.requests.clear();
    transport.ok({{"token", signTrial({machineA(), kT0, kT0 + 30 * kDay})}});
    LicenseManager second(storage.environment(&clock));
    LicenseSync secondSync(second, transport, [&] { return clock; });
    const auto status = secondSync.startup();
    CHECK(status.mode == LicenseMode::Limited);
    CHECK(status.trial.status == TrialStatus::ClockSetBack);
}

TEST_CASE("License sync: after the trial the server is not asked again", "[license][sync][q6]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    FakeTransport transport;
    LicenseSync sync(manager, transport, [&] { return clock; });
    transport.ok({{"token", signTrial({machineA(), kT0, kT0})}});
    sync.startup();
    clock = kT0 + 30 * kDay;
    CHECK(sync.startup().trial.status == TrialStatus::Expired);
    CHECK(transport.requests.size() == 1);
}

TEST_CASE("License sync: a trial token received long ago does not confirm a clock that was set back", "[license][sync][q6]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    std::int64_t monotonic = 5000;
    auto environment = storage.environment(&clock);
    environment.monotonicSeconds = [&] { return monotonic; };
    LicenseManager manager(std::move(environment));

    REQUIRE(manager.evaluate().mode == LicenseMode::Trial);
    // The server's answer of this session: the first day and its time now.
    REQUIRE(manager.storeTrialToken(signTrial({machineA(), kT0, kT0})) == LicenseManager::StoreResult::Stored);

    // The process stays open for 20 days (an evaluation happens, as after an activation): the trial is over.
    clock = kT0 + 20 * kDay;
    monotonic += 20 * kDay;
    CHECK(manager.evaluate().trial.status == TrialStatus::Expired);

    // The clock is set back to the time of the token (within a day of its issue time). The token is 20 days old now:
    // it does not confirm the clock, so the records of day 20 are not dropped and the trial is not back.
    clock = kT0 + kDay / 2;
    const auto status = manager.evaluate();
    CHECK(status.mode == LicenseMode::Limited);
    CHECK(status.trial.status == TrialStatus::ClockSetBack);
}

TEST_CASE("License sync: a fresh trial token still confirms the clock after some time in the same session",
          "[license][sync][q6]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    firstRunAhead(storage, clock); // the clock is fixed to kT0 + 2 days
    std::int64_t monotonic = 100;
    auto environment = storage.environment(&clock);
    environment.monotonicSeconds = [&] { return monotonic; };
    LicenseManager manager(std::move(environment));
    CHECK(manager.evaluate().trial.status == TrialStatus::ClockSetBack);
    REQUIRE(manager.storeTrialToken(signTrial({machineA(), kT0, clock})) == LicenseManager::StoreResult::Stored);
    CHECK(manager.status().trial.status == TrialStatus::Active);

    // Two hours later by both clocks: still the same session, still right.
    clock += 2 * 3600;
    monotonic += 2 * 3600;
    const auto status = manager.evaluate();
    CHECK(status.trial.status == TrialStatus::Active);
    CHECK(status.trial.trialStart == kT0);
}

TEST_CASE("License sync: a clock before 2026 does not ask the server", "[license][sync][q6]")
{
    const std::int64_t dead = kMinPlausibleTimestamp - 3 * kDay; // a dead CMOS battery

    SECTION("with the records of an earlier run")
    {
        FakeStorage storage;
        std::int64_t clock = kT0;
        {
            LicenseManager manager(storage.environment(&clock));
            FakeTransport transport;
            LicenseSync sync(manager, transport, [&] { return clock; });
            transport.ok({{"token", signTrial({machineA(), kT0, kT0})}});
            REQUIRE(sync.startup().mode == LicenseMode::Trial);
        }
        clock = dead;
        LicenseManager manager(storage.environment(&clock));
        FakeTransport transport;
        transport.ok({{"token", signTrial({machineA(), kT0, kT0})}});
        LicenseSync sync(manager, transport, [&] { return clock; });
        const auto status = sync.startup();
        CHECK(status.mode == LicenseMode::Limited);
        CHECK(status.trial.status == TrialStatus::ClockSetBack);
        CHECK(status.trial.clockImplausible);
        CHECK(transport.requests.empty());
    }
    SECTION("without any record: no first day is pinned by the server")
    {
        FakeStorage storage;
        std::int64_t clock = dead;
        LicenseManager manager(storage.environment(&clock));
        FakeTransport transport;
        LicenseSync sync(manager, transport, [&] { return clock; });
        const auto status = sync.startup();
        CHECK(status.mode == LicenseMode::Limited);
        CHECK(status.trial.status == TrialStatus::ClockSetBack);
        CHECK(transport.requests.empty());
    }
    SECTION("a plausible clock that was set back still asks")
    {
        FakeStorage storage;
        std::int64_t clock = kT0 + 5 * kDay;
        {
            LicenseManager manager(storage.environment(&clock));
            FakeTransport transport; // unreachable
            LicenseSync sync(manager, transport, [&] { return clock; });
            REQUIRE(sync.startup().mode == LicenseMode::Trial);
        }
        clock = kT0;
        LicenseManager manager(storage.environment(&clock));
        FakeTransport transport;
        LicenseSync sync(manager, transport, [&] { return clock; });
        CHECK(sync.startup().trial.status == TrialStatus::ClockSetBack);
        CHECK(transport.requests.size() == 1);
    }
}

TEST_CASE("License sync: the credential's kind must be the one that the token's source names", "[license][sync][security]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    FakeTransport transport;
    LicenseSync sync(manager, transport, [&] { return clock; });
    manager.evaluate();

    SECTION("storing a Polar token with the order number of another purchase is refused")
    {
        const auto result = manager.storeLicense(signLicense(sampleLicense()), {LicenseInputKind::BoothOrder, "12345678"});
        CHECK(result == LicenseManager::StoreResult::NeedsCredential);
        CHECK(manager.status().mode != LicenseMode::Licensed);
        CHECK_FALSE(manager.activation().has_value());
    }
    SECTION("an answer of the server whose source does not match the credential is not stored")
    {
        transport.ok({{"token", signLicense(sampleLicense())}}); // a Polar token for an order number
        const auto result = sync.activate("12345678");
        CHECK(result.error == LicenseSync::ActionError::Rejected);
        CHECK(result.status.mode != LicenseMode::Licensed);
    }
    SECTION("a stored record with a credential of the wrong kind is no license, and nothing is re-checked with it")
    {
        writeRecord(storage, &clock, serverRecord(LicenseSource::Polar, LicenseInputKind::BoothOrder, "12345678", kT0));
        CHECK(manager.evaluate().mode == LicenseMode::Trial);
        clock += 400 * kDay;
        const auto status = sync.startup();
        CHECK_FALSE(status.license.has_value());
        for (const auto& request : transport.requests)
            CHECK(request.path != "/v1/refresh");
    }
    SECTION("a matching record is a license")
    {
        writeRecord(storage, &clock, serverRecord(LicenseSource::BoothOrder, LicenseInputKind::BoothOrder, "12345678", kT0));
        CHECK(manager.evaluate().mode == LicenseMode::Licensed);
    }
}
