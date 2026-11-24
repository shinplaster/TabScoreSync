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
 *  - attribute value length and references per value: juce::XmlDocument::readQuotedString appends
 *    every text run and every entity to a juce::String that is reallocated and re-measured at each
 *    step, so one value costs O(length x references): a 2 MiB value of "&amp;" takes 4 s and the
 *    32 MiB size limit would allow tens of minutes, in a parser that cannot be cancelled. Measured
 *    worst case (one long text run followed by the maximum number of references, repeated until the
 *    32 MiB limit) with 16 KiB / 256: 0.5 s. The fixtures' longest attribute value has 31 bytes and
 *    none contains a reference. Entities in text nodes are not affected (the text is collected in a
 *    growing stream: 32 MiB of "&amp;" parse in 0.6 s).
 */
struct XmlLimits
{
    int maxDepth = 64;
    std::size_t maxNodes = 3'000'000;
    std::size_t maxDistinctNames = 1024;
    int maxAttributesPerElement = 32;
    std::size_t maxNameLength = 128;
    /** Length of one attribute value in bytes, as written (references are not expanded). */
    std::size_t maxAttributeValueBytes = 16 * 1024;
    /** Number of '&' characters in one attribute value (every one starts a reference for JUCE). */
    std::size_t maxReferencesPerAttributeValue = 256;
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
 * element, name length, attribute value length or references per attribute value beyond XmlLimits
 * (TooComplex). The reference count is the number of '&' characters, which is at least as strict
 * as juce::XmlDocument (it starts a reference at every '&', valid or not, and never counts any
 * other character as one), so the cost bound holds for whatever the real parser accepts. Values
 * are checked while they are scanned, so an oversize value is rejected without reading it to the
 * end. The text must not contain NUL bytes;
 * callers reject them beforehand.
 *
 * Character references (in attribute values AND in text; juce::XmlDocument decodes nothing else:
 * comments, PIs and CDATA are skipped verbatim and names are not decoded) are accepted only in the
 * forms `&amp;` `&lt;` `&gt;` `&quot;` `&apos;`, `&#[0-9]{1,7};` and `&#x[0-9A-Fa-f]{1,6};` (the
 * `x` in lower case), and the number must be a Unicode scalar value (not 0, not a surrogate, at most
 * 0x10FFFF). Anything else is MalformedXml. juce::XmlDocument::readEntity is lenient: after "&#x"
 * and a non-hex character it skips that character (even a quote or '<'), "&#1" swallows up to 12
 * characters, and "&name" swallows everything up to the next ';' and parses it as markup if it
 * starts with '<'. Any such input makes the real parser's structure differ from the one seen here,
 * which would bypass every limit above. For the accepted forms readEntity consumes exactly the
 * bytes counted here and none of them contains '<', a quote or a second '&'.
 */
PrescanResult prescanXml(std::string_view xml, const XmlLimits& limits = XmlLimits());

} // namespace tss::core
