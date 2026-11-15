// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "TestSupport.h"

#include "core/model/Rational.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <optional>
#include <random>
#include <tuple>
#include <utility>

using tss::core::Rational;

namespace
{
constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
} // namespace

TEST_CASE("Rational is normalized on construction", "[rational]")
{
    const Rational half(2, 4);
    CHECK(half.numerator() == 1);
    CHECK(half.denominator() == 2);

    const Rational negative(3, -6);
    CHECK(negative.numerator() == -1);
    CHECK(negative.denominator() == 2);

    const Rational zero(0, 17);
    CHECK(zero.numerator() == 0);
    CHECK(zero.denominator() == 1);
    CHECK(zero.isZero());

    const Rational integer(6);
    CHECK(integer.numerator() == 6);
    CHECK(integer.denominator() == 1);

    CHECK(Rational() == Rational(0, 1));
    CHECK(Rational(1, 2) == Rational(50, 100));
}

TEST_CASE("Rational survives hostile constructor arguments", "[rational]")
{
    CHECK(Rational(5, 0) == Rational()); // zero denominator yields zero
    CHECK(Rational(0, 0) == Rational());

    const Rational a(kMin, 1);
    CHECK(a.numerator() == -kMax); // INT64_MIN is clamped
    const Rational b(1, kMin);
    CHECK(b.denominator() == kMax);
    CHECK(b.numerator() == -1);
    const Rational c(kMin, kMin);
    CHECK(c == Rational(1));

    // Negating the clamped minimum must not overflow.
    CHECK((-a).numerator() == kMax);
}

TEST_CASE("Rational arithmetic is exact", "[rational]")
{
    CHECK(Rational(1, 4) + Rational(1, 8) == Rational(3, 8));
    CHECK(Rational(1, 4) - Rational(1, 2) == Rational(-1, 4));
    CHECK(Rational(2, 3) * Rational(3, 4) == Rational(1, 2));
    CHECK(Rational(1, 2) / Rational(1, 4) == Rational(2));
    CHECK(Rational(-1, 2) / Rational(-1, 4) == Rational(2));
    CHECK(Rational(1, 2) / Rational(-1, 4) == Rational(-2));

    // Triplet eighths add up to a quarter note without any rounding error.
    Rational sum;
    for (int i = 0; i < 3; ++i)
        sum += Rational(1, 12);
    CHECK(sum == Rational(1, 4));

    // Sixteen sixteenth notes are exactly one whole note.
    Rational bar;
    for (int i = 0; i < 16; ++i)
        bar += Rational(1, 16);
    CHECK(bar == Rational(1));

    CHECK(Rational(1, 3) + Rational(-1, 3) == Rational());
    CHECK(Rational(5, 7) * Rational() == Rational());
}

TEST_CASE("Rational comparison", "[rational]")
{
    CHECK(Rational(1, 3) < Rational(1, 2));
    CHECK(Rational(-1, 2) < Rational(-1, 3));
    CHECK(Rational(-1, 2) < Rational(1, 3));
    CHECK(Rational(1, 2) > Rational(-5));
    CHECK(Rational(2, 4) <= Rational(1, 2));
    CHECK(Rational(3, 7) >= Rational(3, 7));
    CHECK(Rational() == Rational(0, 5));
    CHECK_FALSE(Rational(1, 2) < Rational(1, 2));

    // The cross products do not fit into 64 bits; comparison must still be exact.
    const Rational larger(kMax - 1, kMax);
    const Rational smaller(kMax - 2, kMax - 1);
    CHECK(larger > smaller);
    CHECK(smaller < larger);
    CHECK(-larger < -smaller);
    CHECK(Rational(kMax) > Rational(kMax - 1));
    CHECK(Rational(1, kMax) < Rational(1, kMax - 1));
}

TEST_CASE("Rational toDouble", "[rational]")
{
    CHECK(Rational(1, 4).toDouble() == 0.25);
    CHECK(Rational(-3, 2).toDouble() == -1.5);
    CHECK(Rational().toDouble() == 0.0);
    CHECK(Rational(1, 3).toDouble() == Catch::Approx(0.3333333333));
}

TEST_CASE("Rational overflow is reported, never undefined", "[rational]")
{
    const Rational big(kMax);
    CHECK_FALSE(Rational::tryAdd(big, Rational(1)).has_value());
    CHECK_FALSE(Rational::tryMul(big, Rational(2)).has_value());
    CHECK_FALSE(Rational::trySub(-big, Rational(1)).has_value());
    CHECK_FALSE(Rational::tryAdd(Rational(1, kMax), Rational(1, kMax - 1)).has_value()); // denominator overflows
    CHECK_FALSE(Rational::tryDiv(Rational(1), Rational()).has_value());                  // division by zero

    // Values that fit are still computed.
    CHECK(Rational::tryAdd(Rational(kMax - 1), Rational(1)) == Rational(kMax));
    CHECK(Rational::tryMul(Rational(kMax), Rational(1, kMax)) == Rational(1));
    CHECK(Rational::tryDiv(Rational(1, 2), Rational(1, 4)) == Rational(2));
    CHECK(Rational::tryAdd(big, -big) == Rational());

    // The operators saturate with the sign of the exact result.
    CHECK(big + Rational(1) == Rational(kMax));
    CHECK(-big - Rational(1) == Rational(-kMax));
    CHECK(big * Rational(2) == Rational(kMax));
    CHECK(big * Rational(-2) == Rational(-kMax));
    CHECK(Rational(1) / Rational() == Rational());
}

TEST_CASE("Rational positions in a bar accumulate without drift", "[rational]")
{
    // Quarter-note triplet (1/6) + eighth (1/8) + sixteenth (1/16): all exact.
    Rational position;
    position += Rational(1, 6);
    position += Rational(1, 6);
    position += Rational(1, 6);
    CHECK(position == Rational(1, 2));
    position += Rational(3, 16);
    position += Rational(1, 16);
    CHECK(position == Rational(3, 4));
}

TEST_CASE("Rational addition only fails when the reduced result does not fit", "[rational]")
{
    // The unreduced intermediate numerators exceed 64 bits, but the exact (reduced) sums fit.
    const Rational a1(-1849260870364225333LL, 9);
    const Rational b1(8710495207098295799LL, 33);
    const auto s1 = Rational::tryAdd(a1, b1);
    REQUIRE(s1.has_value());
    CHECK(*s1 == Rational(5789616047288408734LL, 99));
    CHECK(Rational::trySub(b1, -a1) == s1); // same value through the other entry point

    const Rational a2(8081444695658223115LL, 29);
    const Rational b2(-523913324421821864LL, 3);
    const auto s2 = Rational::tryAdd(a2, b2);
    REQUIRE(s2.has_value());
    CHECK(*s2 == Rational(9050847678741835289LL, 87));

    // The same operands with a result that truly does not fit are still reported.
    CHECK_FALSE(Rational::tryAdd(Rational(kMax, 3), Rational(kMax, 5)).has_value());
    CHECK_FALSE(Rational::tryAdd(Rational(kMax - 1, 7), Rational(kMax - 2, 11)).has_value());
}

namespace
{

/** Exact reference arithmetic on juce::BigInteger fractions (independent of Rational's own code). */
struct Reference
{
    juce::BigInteger num;
    juce::BigInteger den; // always positive
};

Reference referenceOf(const Rational& r)
{
    return {juce::BigInteger(static_cast<juce::int64>(r.numerator())),
            juce::BigInteger(static_cast<juce::int64>(r.denominator()))};
}

/** Euclid's algorithm on non-negative values (juce::BigInteger's own GCD subtracts, which is far too slow). */
juce::BigInteger greatestCommonDivisor(juce::BigInteger a, juce::BigInteger b)
{
    while (!b.isZero())
    {
        const juce::BigInteger remainder = a % b;
        a = b;
        b = remainder;
    }
    return a;
}

/** The reduced value, or nullopt when a component does not fit into 63 bits. */
std::optional<Rational> reduced(juce::BigInteger num, juce::BigInteger den)
{
    if (num.isZero())
        return Rational();
    const bool negative = num.isNegative();
    num.setNegative(false);
    const auto divisor = greatestCommonDivisor(num, den);
    num /= divisor;
    den /= divisor;
    if (num.getHighestBit() > 62 || den.getHighestBit() > 62)
        return std::nullopt;
    const auto n = num.toInt64();
    return Rational(negative ? -n : n, den.toInt64());
}

std::optional<Rational> referenceAdd(const Rational& a, const Rational& b)
{
    const auto x = referenceOf(a);
    const auto y = referenceOf(b);
    return reduced(x.num * y.den + y.num * x.den, x.den * y.den);
}

std::optional<Rational> referenceMul(const Rational& a, const Rational& b)
{
    const auto x = referenceOf(a);
    const auto y = referenceOf(b);
    return reduced(x.num * y.num, x.den * y.den);
}

int referenceCompare(const Rational& a, const Rational& b)
{
    const auto x = referenceOf(a);
    const auto y = referenceOf(b);
    return (x.num * y.den).compare(y.num * x.den);
}

std::int64_t randomInteger(std::mt19937_64& rng)
{
    const auto sign = [&](std::int64_t v) { return (rng() & 1U) != 0 ? v : -v; };
    switch (rng() % 7)
    {
    case 0:
        return sign(static_cast<std::int64_t>(1 + rng() % 20));
    case 1:
        return sign(kMax - static_cast<std::int64_t>(rng() % 1000));
    case 2:
        return sign((std::int64_t{1} << (rng() % 62)) + static_cast<std::int64_t>(rng() % 3));
    case 3:
        return sign(static_cast<std::int64_t>(rng() >> 2));
    case 4:
        return sign(static_cast<std::int64_t>(rng() >> 33)); // 31 bits
    case 5:                                                  // a product of small primes, so that many fractions reduce
        return sign(static_cast<std::int64_t>(3 * 5 * 7 * 11 * 13) * static_cast<std::int64_t>(1 + rng() % 100000));
    default:
        return sign(static_cast<std::int64_t>(1 + rng() % 1000000));
    }
}

Rational randomRational(std::mt19937_64& rng)
{
    // Two separate statements: the evaluation order of function arguments is unspecified (MSVC and
    // Clang differ), which would make the generated sequence platform dependent.
    const auto numerator = randomInteger(rng);
    const auto denominator = randomInteger(rng);
    return Rational(numerator, denominator);
}

/** Two fractions whose denominators share a large factor, so the sum often reduces after overflowing. */
std::pair<Rational, Rational> sharedFactorPair(std::mt19937_64& rng)
{
    const auto factor = static_cast<std::int64_t>(1 + rng() % (std::int64_t{1} << 24));
    const auto u = static_cast<std::int64_t>(1 + rng() % 64);
    const auto v = static_cast<std::int64_t>(1 + rng() % 64);
    return {Rational(randomInteger(rng), factor * u), Rational(randomInteger(rng), factor * v)};
}

} // namespace

TEST_CASE("Rational arithmetic agrees with an exact reference", "[rational][differential]")
{
    std::mt19937_64 rng(20261115);
    int overflowed = 0;
    int reducedAfterOverflow = 0;

    for (int round = 0; round < 3000; ++round)
    {
        Rational a = randomRational(rng);
        Rational b = randomRational(rng);
        if (round % 3 == 0)
            std::tie(a, b) = sharedFactorPair(rng);
        CAPTURE(a.numerator(), a.denominator(), b.numerator(), b.denominator());

        const auto sum = Rational::tryAdd(a, b);
        const auto expectedSum = referenceAdd(a, b);
        REQUIRE(sum.has_value() == expectedSum.has_value());
        if (sum)
            REQUIRE(*sum == *expectedSum);
        else
            ++overflowed;

        const auto product = Rational::tryMul(a, b);
        const auto expectedProduct = referenceMul(a, b);
        REQUIRE(product.has_value() == expectedProduct.has_value());
        if (product)
            REQUIRE(*product == *expectedProduct);

        const auto difference = Rational::trySub(a, b);
        const auto expectedDifference = referenceAdd(a, -b);
        REQUIRE(difference.has_value() == expectedDifference.has_value());
        if (difference)
            REQUIRE(*difference == *expectedDifference);

        const int order = referenceCompare(a, b);
        const auto actual = Rational::compare(a, b);
        REQUIRE((actual < 0 ? -1 : (actual > 0 ? 1 : 0)) == order);
        REQUIRE((a == b) == (order == 0));

        // The saturating operators agree wherever the exact result fits.
        if (expectedSum)
            REQUIRE(a + b == *expectedSum);
        if (expectedProduct)
            REQUIRE(a * b == *expectedProduct);

        if (sum)
        {
            // Would the plain 64-bit evaluation (cross-multiplying over the lcm) have overflowed even
            // though the reduced result fits? Those are the pairs that need the exact slow path.
            const auto x = referenceOf(a);
            const auto y = referenceOf(b);
            const auto g = greatestCommonDivisor(x.den, y.den);
            auto t1 = x.num * (y.den / g);
            auto t2 = y.num * (x.den / g);
            const bool sameSign = t1.isNegative() == t2.isNegative();
            t1.setNegative(false);
            t2.setNegative(false);
            if (t1.getHighestBit() > 63 || t2.getHighestBit() > 63 || (x.den * (y.den / g)).getHighestBit() > 63 ||
                (sameSign && (t1 + t2).getHighestBit() > 63))
                ++reducedAfterOverflow;
        }
    }

    // The generators really do exercise the interesting cases.
    CHECK(overflowed > 100);
    // The sequence is identical on every platform (20 such pairs with this seed); keep some margin.
    CHECK(reducedAfterOverflow >= 10);
}

TEST_CASE("Rational division agrees with an exact reference", "[rational][differential]")
{
    std::mt19937_64 rng(777);
    for (int round = 0; round < 1500; ++round)
    {
        const Rational a = randomRational(rng);
        Rational b = randomRational(rng);
        if (b.isZero())
            b = Rational(1);
        CAPTURE(a.numerator(), a.denominator(), b.numerator(), b.denominator());

        const auto x = referenceOf(a);
        auto y = referenceOf(b);
        const bool negative = y.num.isNegative();
        y.num.setNegative(false);
        // a / b = (x.num * y.den) / (x.den * |y.num|), with the sign of b moved to the numerator
        auto num = x.num * y.den;
        if (negative)
            num.negate();
        const auto expected = reduced(num, x.den * y.num);

        const auto actual = Rational::tryDiv(a, b);
        REQUIRE(actual.has_value() == expected.has_value());
        if (actual)
            REQUIRE(*actual == *expected);
    }
}
