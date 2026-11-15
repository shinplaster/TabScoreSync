// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <compare>
#include <cstdint>
#include <optional>

namespace tss::core
{

/**
 * Exact rational number with 64-bit numerator and denominator.
 *
 * Used for note values and positions inside a bar (whole note = 1), so that durations are never
 * subject to floating-point error. Floating point is only produced on request by toDouble().
 *
 * Invariants, established by every constructor and operation:
 *  - the denominator is strictly positive and the fraction is fully reduced (gcd == 1);
 *  - zero is always stored as 0/1;
 *  - neither component is INT64_MIN (so negation never overflows);
 * which makes the defaulted operator== an exact comparison.
 *
 * No operation has undefined behaviour, whatever its inputs. The try* functions return std::nullopt
 * exactly when the fully reduced exact result does not fit into 64-bit components (intermediate
 * values are computed in wider integers where needed). The arithmetic operators are total: when the exact
 * result does not fit they saturate to +-INT64_MAX (and division by zero yields zero). Code that
 * handles untrusted input should use the try* functions and treat std::nullopt as an error.
 */
class Rational
{
public:
    /** Creates zero (0/1). */
    constexpr Rational() noexcept = default;

    /**
     * Creates numerator/denominator, reduced to lowest terms with a positive denominator.
     * A zero denominator yields zero. INT64_MIN components are clamped to -INT64_MAX.
     */
    Rational(std::int64_t numerator, std::int64_t denominator = 1) noexcept;

    constexpr std::int64_t numerator() const noexcept
    {
        return num;
    }

    constexpr std::int64_t denominator() const noexcept
    {
        return den;
    }

    constexpr bool isZero() const noexcept
    {
        return num == 0;
    }

    constexpr bool isNegative() const noexcept
    {
        return num < 0;
    }

    /** Nearest double. Only for the timeline and drawing stages. */
    double toDouble() const noexcept;

    /** Exact arithmetic that reports overflow (or division by zero) as std::nullopt. */
    static std::optional<Rational> tryAdd(const Rational& a, const Rational& b) noexcept;
    static std::optional<Rational> trySub(const Rational& a, const Rational& b) noexcept;
    static std::optional<Rational> tryMul(const Rational& a, const Rational& b) noexcept;
    static std::optional<Rational> tryDiv(const Rational& a, const Rational& b) noexcept;

    /** Three-way comparison that is exact for every pair of values (no overflow). */
    static std::strong_ordering compare(const Rational& a, const Rational& b) noexcept;

    Rational operator-() const noexcept;

    friend Rational operator+(const Rational& a, const Rational& b) noexcept;
    friend Rational operator-(const Rational& a, const Rational& b) noexcept;
    friend Rational operator*(const Rational& a, const Rational& b) noexcept;
    friend Rational operator/(const Rational& a, const Rational& b) noexcept;

    Rational& operator+=(const Rational& other) noexcept
    {
        return *this = *this + other;
    }

    Rational& operator-=(const Rational& other) noexcept
    {
        return *this = *this - other;
    }

    Rational& operator*=(const Rational& other) noexcept
    {
        return *this = *this * other;
    }

    Rational& operator/=(const Rational& other) noexcept
    {
        return *this = *this / other;
    }

    bool operator==(const Rational& other) const noexcept = default;

    friend std::strong_ordering operator<=>(const Rational& a, const Rational& b) noexcept
    {
        return compare(a, b);
    }

private:
    std::int64_t num = 0;
    std::int64_t den = 1;
};

} // namespace tss::core
