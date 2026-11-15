// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/gpif/LoadResult.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace tss::core
{

/**
 * Limits enforced by the XML pre-scan. The defaults suit real Guitar Pro files with a wide margin:
 *
 *  - nesting: real GPIF reaches about 10 levels.
 *  - nodes: elements, attributes, CDATA sections and non-blank text runs together. Real XML needs
 *    roughly 16 bytes or more per node, so the 32 MiB size limit binds at about 2 million nodes for
 *    realistic content; this limit only matters for degenerate input such as millions of "<a/>"
 *    (4 bytes per node).
 *  - distinct names: juce::XmlDocument interns every element and attribute name in one global,
 *    sorted array (O(n) per insertion, under a lock), so many distinct names make parsing
 *    quadratic. The 9 fixtures use 147 to 158 distinct names each (172 in total); 1024 leaves a wide
 *    margin for features they do not use (chords, lyrics, sound banks, ...) and costs about a
 *    microsecond per name.
 *  - attributes per element: the fixtures never exceed 3.
 *  - name length: the longest name in the fixtures has 30 bytes.
 */
struct XmlLimits
{
    int maxDepth = 64;
    std::size_t maxNodes = 3'000'000;
    std::size_t maxDistinctNames = 1024;
    int maxAttributesPerElement = 32;
    std::size_t maxNameLength = 128;
};

struct PrescanResult
{
    LoadError error = LoadError::None;
    std::string message;

    bool ok() const noexcept
    {
        return error == LoadError::None;
    }
};

/**
 * Strict lexical scan that runs before juce::XmlDocument, which parses recursively, allocates one
 * object per node and interns every name. It is deliberately conservative: it accepts the plain XML
 * subset that Guitar Pro writes and rejects anything unusual, even if it is technically valid XML,
 * because the checks only protect if the scanner and the real parser agree on the structure.
 *
 * It fails closed in every state (unterminated tags, quotes, comments, CDATA sections, PIs) and
 * rejects: DTDs and entities, '<' inside a start tag or an attribute value, comments or PIs inside
 * a start tag, attributes without a quoted value, mismatched end tags, text or elements outside the
 * single root element (MalformedXml); and nesting, node count, distinct names, attributes per
 * element or name length beyond XmlLimits (TooComplex). The text must not contain NUL bytes;
 * callers reject them beforehand.
 */
PrescanResult prescanXml(std::string_view xml, const XmlLimits& limits = XmlLimits());

} // namespace tss::core
