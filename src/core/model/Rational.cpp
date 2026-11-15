// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/model/Rational.h"

#include <limits>

namespace tss::core
{

namespace
{

using U64 = std::uint64_t;

constexpr std::int64_t kInt64Max = std::numeric_limits<std::int64_t>::max();
constexpr U64 kInt64MaxU = static_cast<U64>(kInt64Max);

/** Magnitude of v. Well defined for INT64_MIN as well. */
U64 magnitude(std::int64_t v) noexcept
{
    return v < 0 ? (~static_cast<U64>(v)) + 1U : static_cast<U64>(v);
}

U64 gcdU(U64 a, U64 b) noexcept
{
    while (b != 0)
    {
        const U64 t = a % b;
        a = b;
        b = t;
    }
    return a;
}

bool mulOverflows(U64 a, U64 b, U64& out) noexcept
{
    if (a != 0 && b > std::numeric_limits<U64>::max() / a)
        return true;
    out = a * b;
    return false;
}

bool addOverflows(U64 a, U64 b, U64& out) noexcept
{
    if (b > std::numeric_limits<U64>::max() - a)
        return true;
    out = a + b;
    return false;
}

/** Sign-magnitude fraction used for intermediate results. */
struct Wide
{
    bool negative = false;
    U64 num = 0;
    U64 den = 1;
};

Wide widen(std::int64_t n, std::int64_t d) noexcept
{
    return Wide{n < 0, magnitude(n), static_cast<U64>(d)};
}

/** Reduces w and converts it to a Rational; nullopt when a component does not fit. */
std::optional<Rational> narrow(Wide w) noexcept
{
    if (w.num == 0)
        return Rational();
    const U64 g = gcdU(w.num, w.den);
    w.num /= g;
    w.den /= g;
    if (w.num > kInt64MaxU || w.den > kInt64MaxU)
        return std::nullopt;
    const auto n = static_cast<std::int64_t>(w.num);
    return Rational(w.negative ? -n : n, static_cast<std::int64_t>(w.den));
}

int signOf(const Rational& r) noexcept
{
    return r.numerator() > 0 ? 1 : (r.numerator() < 0 ? -1 : 0);
}

Rational saturated(int sign) noexcept
{
    if (sign > 0)
        return Rational(kInt64Max);
    if (sign < 0)
        return Rational(-kInt64Max);
    return Rational();
}

struct U128
{
    U64 hi = 0;
    U64 lo = 0;
};

/** Full 64x64 -> 128 bit product, built from 32-bit limbs. */
U128 mulWide(U64 a, U64 b) noexcept
{
    constexpr U64 kMask = 0xFFFFFFFFULL;
    const U64 a0 = a & kMask;
    const U64 a1 = a >> 32;
    const U64 b0 = b & kMask;
    const U64 b1 = b >> 32;
    const U64 p00 = a0 * b0;
    const U64 p01 = a0 * b1;
    const U64 p10 = a1 * b0;
    const U64 p11 = a1 * b1;
    const U64 mid = (p00 >> 32) + (p01 & kMask) + (p10 & kMask);
    U128 r;
    r.lo = (p00 & kMask) | (mid << 32);
    r.hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
    return r;
}

bool lessThan(const U128& a, const U128& b) noexcept
{
    return a.hi < b.hi || (a.hi == b.hi && a.lo < b.lo);
}

/** a - b, requires a >= b. */
U128 subtract(const U128& a, const U128& b) noexcept
{
    U128 r;
    r.lo = a.lo - b.lo;
    r.hi = a.hi - b.hi - (a.lo < b.lo ? 1U : 0U);
    return r;
}

/** a + b; the callers only pass values below 2^127, so the sum cannot wrap. */
U128 add(const U128& a, const U128& b) noexcept
{
    U128 r;
    r.lo = a.lo + b.lo;
    r.hi = a.hi + b.hi + (r.lo < a.lo ? 1U : 0U);
    return r;
}

/** Schoolbook shift-subtract division, b != 0 and b < 2^127. Only used on the slow path. */
U128 divideWithRemainder(const U128& a, const U128& b, U128& remainder) noexcept
{
    U128 q;
    U128 r;
    for (int bit = 127; bit >= 0; --bit)
    {
        const U64 incoming = bit >= 64 ? (a.hi >> (bit - 64)) & 1U : (a.lo >> bit) & 1U;
        r.hi = (r.hi << 1) | (r.lo >> 63);
        r.lo = (r.lo << 1) | incoming;
        q.hi = (q.hi << 1) | (q.lo >> 63);
        q.lo <<= 1;
        if (!lessThan(r, b))
        {
            r = subtract(r, b);
            q.lo |= 1U;
        }
    }
    remainder = r;
    return q;
}

U128 gcd128(U128 a, U128 b) noexcept
{
    while (b.hi != 0 || b.lo != 0)
    {
        U128 r;
        divideWithRemainder(a, b, r);
        a = b;
        b = r;
    }
    return a;
}

/**
 * Exact sum computed in 128 bits and reduced before it is narrowed. Slow, but only reached when the
 * 64-bit fast path overflows, which lets tryAdd fail exactly when the reduced result does not fit.
 */
std::optional<Rational> addExact(const Wide& x, const Wide& y) noexcept
{
    const U64 g = gcdU(x.den, y.den);
    const U64 xDen = x.den / g;
    const U64 yDen = y.den / g;

    const U128 t1 = mulWide(x.num, yDen);
    const U128 t2 = mulWide(y.num, xDen);
    const U128 den = mulWide(x.den, yDen);

    U128 num;
    bool negative = x.negative;
    if (x.negative == y.negative)
    {
        num = add(t1, t2);
    }
    else if (!lessThan(t1, t2))
    {
        num = subtract(t1, t2);
    }
    else
    {
        num = subtract(t2, t1);
        negative = y.negative;
    }
    if (num.hi == 0 && num.lo == 0)
        return Rational();

    const U128 common = gcd128(num, den);
    U128 unusedRemainder;
    const U128 reducedNum = divideWithRemainder(num, common, unusedRemainder);
    const U128 reducedDen = divideWithRemainder(den, common, unusedRemainder);
    if (reducedNum.hi != 0 || reducedNum.lo > kInt64MaxU || reducedDen.hi != 0 || reducedDen.lo > kInt64MaxU)
        return std::nullopt;
    const auto n = static_cast<std::int64_t>(reducedNum.lo);
    return Rational(negative ? -n : n, static_cast<std::int64_t>(reducedDen.lo));
}

} // namespace

Rational::Rational(std::int64_t numerator, std::int64_t denominator) noexcept
{
    if (denominator == 0 || numerator == 0)
        return; // stays 0/1

    constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
    if (numerator == kMin)
        numerator = -kInt64Max;
    if (denominator == kMin)
        denominator = -kInt64Max;

    if (denominator < 0)
    {
        numerator = -numerator;
        denominator = -denominator;
    }

    const auto g = static_cast<std::int64_t>(gcdU(magnitude(numerator), static_cast<U64>(denominator)));
    num = numerator / g;
    den = denominator / g;
}

double Rational::toDouble() const noexcept
{
    return static_cast<double>(num) / static_cast<double>(den);
}

std::optional<Rational> Rational::tryAdd(const Rational& a, const Rational& b) noexcept
{
    const Wide x = widen(a.num, a.den);
    const Wide y = widen(b.num, b.den);

    const U64 g = gcdU(x.den, y.den);
    const U64 xDen = x.den / g;
    const U64 yDen = y.den / g;

    U64 t1 = 0;
    U64 t2 = 0;
    U64 den = 0;
    if (mulOverflows(x.num, yDen, t1) || mulOverflows(y.num, xDen, t2) || mulOverflows(x.den, yDen, den))
        return addExact(x, y);

    Wide r;
    r.den = den;
    if (x.negative == y.negative || t1 == 0 || t2 == 0)
    {
        // Signs agree (or one side is zero): the magnitudes add.
        if (addOverflows(t1, t2, r.num))
            return addExact(x, y);
        r.negative = t1 == 0 ? y.negative : x.negative;
    }
    else if (t1 >= t2)
    {
        r.num = t1 - t2;
        r.negative = x.negative;
    }
    else
    {
        r.num = t2 - t1;
        r.negative = y.negative;
    }
    return narrow(r);
}

std::optional<Rational> Rational::trySub(const Rational& a, const Rational& b) noexcept
{
    return tryAdd(a, -b);
}

std::optional<Rational> Rational::tryMul(const Rational& a, const Rational& b) noexcept
{
    if (a.num == 0 || b.num == 0)
        return Rational();

    const Wide x = widen(a.num, a.den);
    const Wide y = widen(b.num, b.den);

    // Cross-reduce first so that the products are as small as possible.
    const U64 g1 = gcdU(x.num, y.den);
    const U64 g2 = gcdU(y.num, x.den);

    Wide r;
    r.negative = x.negative != y.negative;
    if (mulOverflows(x.num / g1, y.num / g2, r.num) || mulOverflows(x.den / g2, y.den / g1, r.den))
        return std::nullopt;
    return narrow(r);
}

std::optional<Rational> Rational::tryDiv(const Rational& a, const Rational& b) noexcept
{
    if (b.num == 0)
        return std::nullopt;
    // The reciprocal of a normalized value is always representable (no component is INT64_MIN).
    const Rational reciprocal(b.num < 0 ? -b.den : b.den, b.num < 0 ? -b.num : b.num);
    return tryMul(a, reciprocal);
}

std::strong_ordering Rational::compare(const Rational& a, const Rational& b) noexcept
{
    const int sa = signOf(a);
    const int sb = signOf(b);
    if (sa != sb)
        return sa < sb ? std::strong_ordering::less : std::strong_ordering::greater;
    if (sa == 0)
        return std::strong_ordering::equal;

    // Same non-zero sign: compare |a.num| * b.den with |b.num| * a.den exactly.
    const U128 lhs = mulWide(magnitude(a.num), static_cast<U64>(b.den));
    const U128 rhs = mulWide(magnitude(b.num), static_cast<U64>(a.den));
    std::strong_ordering magnitudeOrder = std::strong_ordering::equal;
    if (lhs.hi != rhs.hi)
        magnitudeOrder = lhs.hi < rhs.hi ? std::strong_ordering::less : std::strong_ordering::greater;
    else if (lhs.lo != rhs.lo)
        magnitudeOrder = lhs.lo < rhs.lo ? std::strong_ordering::less : std::strong_ordering::greater;

    if (sa > 0)
        return magnitudeOrder;
    return 0 <=> magnitudeOrder; // both negative: the larger magnitude is the smaller value
}

Rational Rational::operator-() const noexcept
{
    Rational r;
    r.num = -num; // safe: num is never INT64_MIN
    r.den = den;
    return r;
}

Rational operator+(const Rational& a, const Rational& b) noexcept
{
    if (const auto r = Rational::tryAdd(a, b))
        return *r;
    // The exact sum does not fit. Its sign is the sign of a - (-b).
    const auto order = Rational::compare(a, -b);
    return saturated(order > 0 ? 1 : (order < 0 ? -1 : 0));
}

Rational operator-(const Rational& a, const Rational& b) noexcept
{
    return a + (-b);
}

Rational operator*(const Rational& a, const Rational& b) noexcept
{
    if (const auto r = Rational::tryMul(a, b))
        return *r;
    return saturated(signOf(a) * signOf(b));
}

Rational operator/(const Rational& a, const Rational& b) noexcept
{
    if (b.isZero())
        return Rational();
    if (const auto r = Rational::tryDiv(a, b))
        return *r;
    return saturated(signOf(a) * signOf(b));
}

} // namespace tss::core
