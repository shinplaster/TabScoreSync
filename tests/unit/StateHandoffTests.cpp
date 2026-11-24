// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/hash/Sha256.h"
#include "core/state/PluginStateBytes.h"
#include "core/state/StateHandoff.h"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <juce_core/juce_core.h>

using namespace tss::core;

namespace
{

std::string asString(const juce::MemoryBlock& block)
{
    return std::string(static_cast<const char*>(block.getData()), block.getSize());
}

/** Builds the wrapper written by juce::AudioProcessor::copyXmlToBinary. */
std::vector<unsigned char> juceWrapper(const std::string& text)
{
    std::vector<unsigned char> bytes;
    const std::uint32_t magic = 0x21324356;
    const auto length = static_cast<std::uint32_t>(text.size());
    for (int i = 0; i < 4; ++i)
        bytes.push_back(static_cast<unsigned char>((magic >> (8 * i)) & 0xff));
    for (int i = 0; i < 4; ++i)
        bytes.push_back(static_cast<unsigned char>((length >> (8 * i)) & 0xff));
    bytes.insert(bytes.end(), text.begin(), text.end());
    bytes.push_back(0);
    return bytes;
}

} // namespace

TEST_CASE("StateHandoff: offer then take", "[state][handoff]")
{
    StateHandoff handoff(64);
    juce::MemoryBlock out;

    CHECK_FALSE(handoff.hasPending());
    CHECK_FALSE(handoff.take(out));

    REQUIRE(handoff.offer("hello", 5));
    CHECK(handoff.hasPending());
    REQUIRE(handoff.take(out));
    CHECK(asString(out) == "hello");
    CHECK_FALSE(handoff.hasPending());
    CHECK_FALSE(handoff.take(out));
    CHECK(handoff.droppedCount() == 0);
}

TEST_CASE("StateHandoff: a newer block replaces a pending one", "[state][handoff]")
{
    StateHandoff handoff(64);
    REQUIRE(handoff.offer("first", 5));
    REQUIRE(handoff.offer("second!", 7));

    juce::MemoryBlock out;
    REQUIRE(handoff.take(out));
    CHECK(asString(out) == "second!");
    CHECK(handoff.droppedCount() == 0);
}

TEST_CASE("StateHandoff: too large, empty and null blocks", "[state][handoff]")
{
    StateHandoff handoff(8);
    const std::string big(9, 'x');

    CHECK_FALSE(handoff.offer(big.data(), big.size()));
    CHECK(handoff.droppedCount() == 1);
    CHECK_FALSE(handoff.hasPending());

    CHECK_FALSE(handoff.offer(nullptr, 4));
    CHECK_FALSE(handoff.offer("a", 0));
    CHECK(handoff.droppedCount() == 1); // these are not counted as drops

    // Exactly the capacity fits.
    const std::string fits(8, 'y');
    CHECK(handoff.offer(fits.data(), fits.size()));
    juce::MemoryBlock out;
    REQUIRE(handoff.take(out));
    CHECK(asString(out) == fits);
}

TEST_CASE("StateHandoff: peek leaves the block pending", "[state][handoff]")
{
    StateHandoff handoff(64);
    juce::MemoryBlock out;
    CHECK_FALSE(handoff.peek(out));

    REQUIRE(handoff.offer("keep", 4));
    REQUIRE(handoff.peek(out));
    CHECK(asString(out) == "keep");
    CHECK(handoff.hasPending());

    juce::MemoryBlock again;
    REQUIRE(handoff.take(again));
    CHECK(asString(again) == "keep");
}

TEST_CASE("StateHandoff: concurrent producer never yields a torn block", "[state][handoff][thread]")
{
    constexpr std::size_t kSize = 256;
    StateHandoff handoff(kSize);
    std::atomic<bool> stop{false};

    // Each block repeats one byte value, so any torn copy shows up as mixed bytes.
    std::thread producer(
        [&]
        {
            unsigned char value = 1;
            std::vector<unsigned char> block(kSize);
            while (!stop.load())
            {
                std::memset(block.data(), value, kSize);
                handoff.offer(block.data(), block.size());
                value = static_cast<unsigned char>(value % 250 + 1);
            }
        });

    int taken = 0;
    bool consistent = true;
    juce::MemoryBlock out;
    // Keep going until the producer has delivered at least one block (it may start late).
    for (int i = 0; (i < 200000 || taken == 0) && consistent && i < 200000000; ++i)
    {
        const bool got = (i % 4 == 0) ? handoff.peek(out) : handoff.take(out);
        if (!got)
            continue;
        ++taken;
        const auto* bytes = static_cast<const unsigned char*>(out.getData());
        consistent = out.getSize() == kSize;
        for (std::size_t j = 1; consistent && j < out.getSize(); ++j)
            consistent = bytes[j] == bytes[0];
    }
    stop.store(true);
    producer.join();

    CHECK(consistent);
    CHECK(taken > 0);
}

TEST_CASE("parseStateBytes: plain text round trip", "[state][bytes]")
{
    PluginState state;
    state.filePath = "C:/music/song.gp";
    state.sync.anchorDawPpq = 16.0;
    state.sync.expandRepeats = false;
    state.editorWidth = 1000;
    state.editorHeight = 700;

    const auto serialized = serializeState(state);
    REQUIRE(serialized.has_value());
    const auto& bytes = *serialized;
    REQUIRE(bytes.getSize() > 0);
    // No terminating NUL and no XML header.
    CHECK(static_cast<const char*>(bytes.getData())[bytes.getSize() - 1] == '>');
    CHECK(asString(bytes).find("<?xml") == std::string::npos);

    const auto parsed = parseStateBytes(bytes.getData(), bytes.getSize());
    REQUIRE(parsed.has_value());
    CHECK(parsed->filePath == state.filePath);
    CHECK(parsed->sync == state.sync);
    CHECK(parsed->editorWidth == 1000);
    CHECK(parsed->editorHeight == 700);
}

TEST_CASE("parseStateBytes: Phase 0 binary wrapper yields defaults", "[state][bytes]")
{
    const auto wrapped = juceWrapper("<TabScoreSyncState version=\"1\"/>");
    const auto parsed = parseStateBytes(wrapped.data(), wrapped.size());
    REQUIRE(parsed.has_value());
    CHECK(parsed->filePath.isEmpty());
    CHECK(parsed->sync == SyncSettings{});
    CHECK(parsed->editorWidth == 0);
}

TEST_CASE("parseStateBytes: wrapper with a wrong declared length and garbage", "[state][bytes]")
{
    auto wrapped = juceWrapper("<TabScoreSyncState version=\"1\"/>");
    wrapped[4] = 0xff; // declared length larger than the data: clamped to what is there
    wrapped[5] = 0xff;
    CHECK(parseStateBytes(wrapped.data(), wrapped.size()).has_value());

    CHECK_FALSE(parseStateBytes(nullptr, 0).has_value());
    const unsigned char junk[] = {1, 2, 3, 4, 5};
    CHECK_FALSE(parseStateBytes(junk, sizeof(junk)).has_value());
    const std::string wrongRoot = "<Other/>";
    CHECK_FALSE(parseStateBytes(wrongRoot.data(), wrongRoot.size()).has_value());
    const unsigned char magicOnly[] = {0x56, 0x43, 0x32, 0x21};
    CHECK_FALSE(parseStateBytes(magicOnly, sizeof(magicOnly)).has_value());
}

TEST_CASE("StateHandoff: discard drops a pending block without copying it", "[state][handoff]")
{
    StateHandoff handoff(64);
    CHECK(handoff.discard()); // nothing pending is fine

    REQUIRE(handoff.offer("old", 3));
    REQUIRE(handoff.hasPending());
    CHECK(handoff.discard());
    CHECK_FALSE(handoff.hasPending());
    juce::MemoryBlock out;
    CHECK_FALSE(handoff.take(out));
    CHECK_FALSE(handoff.peek(out));

    // The slot is reusable afterwards and a newer block is not affected by the earlier discard.
    REQUIRE(handoff.offer("new", 3));
    REQUIRE(handoff.take(out));
    CHECK(asString(out) == "new");
    CHECK(handoff.droppedCount() == 0);
}

TEST_CASE("StateHandoff: take and peek leave the slot usable", "[state][handoff]")
{
    StateHandoff handoff(64);
    juce::MemoryBlock out;

    for (int round = 0; round < 3; ++round)
    {
        REQUIRE(handoff.offer("abc", 3));
        REQUIRE(handoff.peek(out));
        REQUIRE(handoff.peek(out));
        REQUIRE(handoff.take(out));
        CHECK_FALSE(handoff.hasPending());
    }
    CHECK(handoff.droppedCount() == 0);
}

TEST_CASE("StateHandoff: sequence numbers increase and order blocks against applied states", "[state][handoff]")
{
    StateHandoff handoff(64);
    juce::MemoryBlock out;
    std::uint64_t first = 0;
    std::uint64_t second = 0;

    REQUIRE(handoff.offer("one", 3));
    REQUIRE(handoff.peek(out, &first));
    CHECK(first > 0);
    // peek does not change the sequence of a pending block.
    std::uint64_t again = 0;
    REQUIRE(handoff.peek(out, &again));
    CHECK(again == first);

    // A newer block replaced the pending one and carries a newer sequence.
    REQUIRE(handoff.offer("two", 3));
    REQUIRE(handoff.take(out, &second));
    CHECK(second > first);
    CHECK(asString(out) == "two");

    // The scenario behind the stale-block guard: a block is pending, a state is applied outside the
    // slot (message thread) and the stale block could not be discarded. The applied state's number
    // is newer than the block's, so the consumer can tell the block is stale; a block offered after
    // that is newer again.
    REQUIRE(handoff.offer("stale", 5));
    const std::uint64_t appliedSequence = handoff.nextSequence();
    std::uint64_t staleSequence = 0;
    REQUIRE(handoff.take(out, &staleSequence));
    CHECK(staleSequence < appliedSequence);

    REQUIRE(handoff.offer("fresh", 5));
    std::uint64_t freshSequence = 0;
    REQUIRE(handoff.take(out, &freshSequence));
    CHECK(freshSequence > appliedSequence);

    // Numbers handed out by nextSequence() never repeat and never collide with block numbers.
    const auto a = handoff.nextSequence();
    const auto b = handoff.nextSequence();
    CHECK(b > a);
    CHECK(a > freshSequence);

    // A dropped offer consumes no sequence number that a later block could not exceed.
    StateHandoff small(2);
    CHECK_FALSE(small.offer("toolong", 7));
    REQUIRE(small.offer("ok", 2));
    std::uint64_t okSequence = 0;
    REQUIRE(small.take(out, &okSequence));
    CHECK(okSequence >= 1);
}

TEST_CASE("StateHandoff: sequences stay ordered with concurrent producers and applied states",
          "[state][handoff][thread]")
{
    StateHandoff handoff(16);
    std::atomic<bool> stop{false};
    std::thread producer(
        [&]
        {
            while (!stop.load())
                handoff.offer("abcdefgh", 8);
        });

    // Blocks come out in the order they were stamped, and the numbers handed out for applied
    // states strictly increase. (A block that becomes ready right after a state took a number may
    // carry a smaller one: that is a concurrent call, and the later arrival is treated as newer
    // only by the sequence, which is what the stale-block guard relies on, so it is not checked.)
    std::uint64_t lastBlock = 0;
    std::uint64_t lastApplied = 0;
    bool increasing = true;
    juce::MemoryBlock out;
    for (int i = 0; i < 100000; ++i)
    {
        std::uint64_t sequence = 0;
        if ((i % 3 == 0) ? handoff.take(out, &sequence) : handoff.peek(out, &sequence))
        {
            increasing = increasing && sequence >= lastBlock;
            lastBlock = sequence;
        }
        if (i % 7 == 0)
        {
            const auto applied = handoff.nextSequence();
            increasing = increasing && applied > lastApplied;
            lastApplied = applied;
        }
    }
    stop.store(true);
    producer.join();
    CHECK(increasing);
}

TEST_CASE("parseStateBytes: the wrapper path validates UTF-8 too", "[state][bytes][utf8]")
{
    const std::string good = "<TabScoreSyncState version=\"1\"><File path=\"C:/a.gp\"/></TabScoreSyncState>";
    const auto goodWrapped = juceWrapper(good);
    REQUIRE(parseStateBytes(goodWrapped.data(), goodWrapped.size()).has_value());

    // A lead byte right before the closing quote, with the wrapper's own terminating NUL after it.
    const std::string leadBeforeQuote =
        "<TabScoreSyncState version=\"1\"><File path=\"C:/a.gp\xE3\"/></TabScoreSyncState>";
    const auto wrapped = juceWrapper(leadBeforeQuote);
    CHECK_FALSE(parseStateBytes(wrapped.data(), wrapped.size()).has_value());
    CHECK_FALSE(parseStateBytes(leadBeforeQuote.data(), leadBeforeQuote.size()).has_value());

    // A lead byte as the very last byte of the text (followed by the terminating NUL, which is trimmed).
    const std::string leadAtEnd = good + "\xC3";
    const auto wrappedEnd = juceWrapper(leadAtEnd);
    CHECK_FALSE(parseStateBytes(wrappedEnd.data(), wrappedEnd.size()).has_value());
    CHECK_FALSE(parseStateBytes(leadAtEnd.data(), leadAtEnd.size()).has_value());

    // Overlong and surrogate encodings inside the wrapper.
    const std::string overlong = "<TabScoreSyncState version=\"1\"><File path=\"C:\xC0\xAF"
                                 "a.gp\"/></TabScoreSyncState>";
    const auto wrappedOverlong = juceWrapper(overlong);
    CHECK_FALSE(parseStateBytes(wrappedOverlong.data(), wrappedOverlong.size()).has_value());
    const std::string surrogate = "<TabScoreSyncState version=\"1\"><File path=\"C:/\xED\xA0\x80"
                                  "a.gp\"/></TabScoreSyncState>";
    const auto wrappedSurrogate = juceWrapper(surrogate);
    CHECK_FALSE(parseStateBytes(wrappedSurrogate.data(), wrappedSurrogate.size()).has_value());

    // A valid Japanese path in a wrapper still loads.
    const std::string japanese =
        "<TabScoreSyncState version=\"1\"><File path=\"C:/\xE6\x9B\xB2/\xE3\x83\x86.gp\"/></TabScoreSyncState>";
    const auto wrappedJapanese = juceWrapper(japanese);
    const auto parsed = parseStateBytes(wrappedJapanese.data(), wrappedJapanese.size());
    REQUIRE(parsed.has_value());
    CHECK(parsed->filePath == juce::String(juce::CharPointer_UTF8("C:/\xE6\x9B\xB2/\xE3\x83\x86.gp")));
}

TEST_CASE("serializeState returns a value and the text parses back", "[state][bytes]")
{
    PluginState state;
    state.filePath = "C:/music/song.gp";
    const auto bytes = serializeState(state);
    REQUIRE(bytes.has_value());
    const auto parsed = parseStateBytes(bytes->getData(), bytes->getSize());
    REQUIRE(parsed.has_value());
    CHECK(parsed->filePath == state.filePath);
}

// ------------------------------------------------------------------------------------------------
// Blocks above the preallocated capacity (a state that embeds a score; Phase 3e)
// ------------------------------------------------------------------------------------------------

TEST_CASE("StateHandoff: a block above the capacity is accepted up to the maximum", "[state][handoff][large]")
{
    StateHandoff handoff(64, 4096);
    CHECK(handoff.capacity() == 64);
    CHECK(handoff.maxBlockSize() == 4096);

    const std::string big(4000, 'q');
    REQUIRE(handoff.offer(big.data(), big.size()));
    CHECK(handoff.hasPending());
    CHECK(handoff.droppedCount() == 0);

    juce::MemoryBlock out;
    std::uint64_t sequence = 0;
    REQUIRE(handoff.peek(out, &sequence)); // peek is correct with a grown buffer ...
    CHECK(asString(out) == big);
    CHECK(sequence == 1);
    CHECK(handoff.hasPending());

    juce::MemoryBlock taken;
    REQUIRE(handoff.take(taken, &sequence)); // ... and so is take
    CHECK(asString(taken) == big);
    CHECK(sequence == 1);
    CHECK_FALSE(handoff.hasPending());
    CHECK_FALSE(handoff.take(taken));
}

TEST_CASE("StateHandoff: a block larger than the maximum is dropped and counted", "[state][handoff][large]")
{
    StateHandoff handoff(64, 1000);
    const std::string tooBig(1001, 'x');
    CHECK_FALSE(handoff.offer(tooBig.data(), tooBig.size()));
    CHECK(handoff.droppedCount() == 1);
    CHECK_FALSE(handoff.hasPending());

    const std::string exactly(1000, 'y');
    CHECK(handoff.offer(exactly.data(), exactly.size()));
    juce::MemoryBlock out;
    REQUIRE(handoff.take(out));
    CHECK(out.getSize() == 1000);

    // Without a maximum, the base capacity is the limit (as before).
    StateHandoff plain(64);
    CHECK(plain.maxBlockSize() == 64);
    const std::string over(65, 'z');
    CHECK_FALSE(plain.offer(over.data(), over.size()));
    CHECK(plain.droppedCount() == 1);
}

TEST_CASE("StateHandoff: the buffer shrinks back after a take or a discard", "[state][handoff][large]")
{
    StateHandoff handoff(64, 100000);
    const std::string big(50000, 'b');
    CHECK(handoff.currentBufferCapacity() == 64);

    // After a take, a small block and a big one both work, many times over.
    for (int round = 0; round < 3; ++round)
    {
        REQUIRE(handoff.offer(big.data(), big.size()));
        CHECK(handoff.currentBufferCapacity() == big.size()); // grown for the big block
        juce::MemoryBlock out;
        REQUIRE(handoff.take(out));
        CHECK(asString(out) == big);
        CHECK(handoff.currentBufferCapacity() == 64); // given back by take()

        REQUIRE(handoff.offer("tiny", 4));
        REQUIRE(handoff.take(out));
        CHECK(asString(out) == "tiny");
    }

    // A discard of a big block leaves the slot empty and usable.
    REQUIRE(handoff.offer(big.data(), big.size()));
    CHECK(handoff.currentBufferCapacity() == big.size());
    CHECK(handoff.discard());
    CHECK(handoff.currentBufferCapacity() == 64); // given back by discard()
    CHECK_FALSE(handoff.hasPending());
    juce::MemoryBlock out;
    CHECK_FALSE(handoff.take(out));
    REQUIRE(handoff.offer("after", 5));
    REQUIRE(handoff.take(out));
    CHECK(asString(out) == "after");

    // A peek keeps a big block (and its buffer) pending.
    REQUIRE(handoff.offer(big.data(), big.size()));
    REQUIRE(handoff.peek(out));
    REQUIRE(handoff.peek(out));
    CHECK(asString(out) == big);
    CHECK(handoff.currentBufferCapacity() == big.size()); // a peek keeps it
    REQUIRE(handoff.take(out));
    CHECK(asString(out) == big);
    CHECK(handoff.droppedCount() == 0);
}

TEST_CASE("StateHandoff: sequence numbers stay in order across a grown buffer", "[state][handoff][large]")
{
    StateHandoff handoff(16, 10000);
    const std::string big(5000, 'a');
    std::uint64_t first = 0, second = 0, third = 0;
    juce::MemoryBlock out;

    REQUIRE(handoff.offer("small-1", 7));
    REQUIRE(handoff.take(out, &first));
    REQUIRE(handoff.offer(big.data(), big.size()));
    REQUIRE(handoff.take(out, &second));
    REQUIRE(handoff.offer("small-2", 7));
    REQUIRE(handoff.take(out, &third));
    CHECK(first == 1);
    CHECK(second == 2);
    CHECK(third == 3);
    CHECK(asString(out) == "small-2");

    // A big block replaces a pending small one (the newest wins) and the other way round.
    REQUIRE(handoff.offer("old", 3));
    REQUIRE(handoff.offer(big.data(), big.size()));
    REQUIRE(handoff.offer("newest", 6));
    REQUIRE(handoff.take(out, &first));
    CHECK(asString(out) == "newest");
    CHECK(first == 6);
    CHECK(handoff.nextSequence() == 7);
}

TEST_CASE("StateHandoff: a big block that was never taken does not break the next offers", "[state][handoff][large]")
{
    StateHandoff handoff(32, 8192);
    const std::string a(8000, 'a');
    const std::string b(7000, 'b');
    REQUIRE(handoff.offer(a.data(), a.size()));
    REQUIRE(handoff.offer(b.data(), b.size())); // replaces a pending block that already grew the buffer
    juce::MemoryBlock out;
    REQUIRE(handoff.take(out));
    CHECK(asString(out) == b);
}

TEST_CASE("StateHandoff: a state that embeds a score goes through the hand-off", "[state][handoff][large]")
{
    PluginState state;
    state.filePath = "/music/song.gp";
    const std::string payload(300 * 1024, 'p'); // far above the 64 KiB base capacity
    state.embeddedBytes = std::make_shared<const juce::MemoryBlock>(payload.data(), payload.size());
    state.embeddedSha256 = tss::core::sha256Hex(payload.data(), payload.size());

    const auto bytes = serializeState(state);
    REQUIRE(bytes.has_value());

    StateHandoff handoff(64 * 1024, kMaxStateBlockBytes);
    REQUIRE(handoff.offer(bytes->getData(), bytes->getSize()));
    juce::MemoryBlock out;
    REQUIRE(handoff.take(out));
    const auto read = parseStateBytes(out.getData(), out.getSize());
    REQUIRE(read.has_value());
    REQUIRE(read->embeddedBytes != nullptr);
    CHECK(read->embeddedBytes->getSize() == payload.size());
    CHECK(read->filePath == state.filePath);
}

TEST_CASE("StateHandoff: concurrent small and large blocks stay intact and in order", "[state][handoff][large][thread]")
{
    constexpr std::size_t kSmall = 20;
    constexpr std::size_t kLarge = 5000;
    StateHandoff handoff(64, kLarge);
    std::atomic<bool> stop{false};

    // Each block repeats one byte value, so any torn copy shows up as mixed bytes.
    std::thread producer(
        [&]
        {
            unsigned char value = 1;
            std::uint64_t n = 0;
            std::vector<unsigned char> small(kSmall), large(kLarge);
            while (!stop.load())
            {
                const bool useLarge = (n++ % 3) == 0;
                auto& block = useLarge ? large : small;
                std::memset(block.data(), value, block.size());
                handoff.offer(block.data(), block.size());
                value = static_cast<unsigned char>(value % 250 + 1);
            }
        });

    bool intact = true;
    bool ordered = true;
    int taken = 0;
    std::uint64_t lastTaken = 0;
    const auto check = [&](const juce::MemoryBlock& block)
    {
        if (block.getSize() != kSmall && block.getSize() != kLarge)
            return false;
        const auto* bytes = static_cast<const unsigned char*>(block.getData());
        for (std::size_t i = 1; i < block.getSize(); ++i)
            if (bytes[i] != bytes[0])
                return false;
        return true;
    };

    juce::MemoryBlock out;
    // Runs for at least 300 ms AND until enough blocks were taken: under load the producer may not get scheduled for a
    // while. The long cap only keeps a broken producer from hanging the test.
    constexpr int kMinTaken = 20;
    // Elapsed time as a difference of the unsigned counter, so that a wrap of the counter cannot end the loop early.
    const auto start = juce::Time::getMillisecondCounter();
    const auto elapsedMs = [start] { return juce::Time::getMillisecondCounter() - start; };
    for (int i = 0; intact && ordered && elapsedMs() < 20000u && (elapsedMs() < 300u || taken < kMinTaken); ++i)
    {
        std::uint64_t sequence = 0;
        switch (i % 5)
        {
        case 0:
        case 1:
            if (handoff.take(out, &sequence))
            {
                ++taken;
                intact = intact && check(out);
                ordered = ordered && sequence > lastTaken;
                lastTaken = sequence;
            }
            break;
        case 2:
        case 3:
            if (handoff.peek(out, &sequence))
            {
                intact = intact && check(out);
                ordered = ordered && sequence > lastTaken; // whatever is pending is newer than what was taken
            }
            break;
        default:
            handoff.discard();
            break;
        }
    }
    stop.store(true);
    producer.join();

    CHECK(intact);
    CHECK(ordered);
    CHECK(taken >= kMinTaken);
    handoff.discard();
    CHECK(handoff.currentBufferCapacity() == 64);
}
