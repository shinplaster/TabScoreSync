// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/gpif/XmlPrescan.h"

#include <algorithm>
#include <cstddef>
#include <unordered_set>
#include <vector>

namespace tss::core
{

namespace
{

bool isSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool isNameStart(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == ':';
}

bool isNameChar(char c)
{
    return isNameStart(c) || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

PrescanResult malformed(const char* message)
{
    return PrescanResult{LoadError::MalformedXml, message};
}

PrescanResult tooComplex(const char* message)
{
    return PrescanResult{LoadError::TooComplex, message};
}

int hexValue(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/**
 * Length in bytes of the character reference that starts with the '&' at s[at], or 0 when it is not
 * one of the accepted forms (see XmlPrescan.h). Only references for which juce::XmlDocument::readEntity
 * consumes exactly these bytes are accepted: it takes the five named entities by their ';'-terminated
 * spelling, and a numeric one up to the first ';' with no other character in between.
 */
std::size_t referenceLength(std::string_view s, std::size_t at)
{
    const std::string_view rest = s.substr(at);
    for (const std::string_view named : {"&amp;", "&lt;", "&gt;", "&quot;", "&apos;"})
        if (rest.substr(0, named.size()) == named)
            return named.size();

    if (rest.size() < 4 || rest[1] != '#')
        return 0;

    const bool hex = rest[2] == 'x';
    const std::size_t digitsStart = hex ? 3 : 2;
    const std::size_t maxDigits = hex ? 6 : 7;
    unsigned long value = 0;
    std::size_t k = digitsStart;
    for (; k < rest.size() && k - digitsStart <= maxDigits; ++k)
    {
        if (rest[k] == ';')
            break;
        const int digit = hex ? hexValue(rest[k]) : (rest[k] >= '0' && rest[k] <= '9' ? rest[k] - '0' : -1);
        if (digit < 0)
            return 0;
        value = value * (hex ? 16UL : 10UL) + static_cast<unsigned long>(digit);
    }
    if (k >= rest.size() || rest[k] != ';' || k == digitsStart || k - digitsStart > maxDigits)
        return 0;
    // NUL, UTF-16 surrogates and values beyond Unicode would put invalid text into the DOM.
    if (value == 0 || value > 0x10FFFFUL || (value >= 0xD800UL && value <= 0xDFFFUL))
        return 0;
    return k + 1;
}

} // namespace

PrescanResult prescanXml(std::string_view s, const XmlLimits& limits)
{
    const std::size_t n = s.size();
    std::size_t i = 0;
    std::size_t nodes = 0;
    std::vector<std::string_view> open;
    // The views point into s, which outlives the set.
    std::unordered_set<std::string_view> names;
    bool rootSeen = false;
    bool rootClosed = false;

    const auto startsWith = [&](std::size_t at, std::string_view prefix)
    { return s.substr(at, prefix.size()) == prefix; };
    const auto skipSpace = [&](std::size_t& at)
    {
        while (at < n && isSpace(s[at]))
            ++at;
    };
    const auto readName = [&](std::size_t& at) -> std::string_view
    {
        const std::size_t start = at;
        if (at >= n || !isNameStart(s[at]))
            return {};
        // Stop one past the limit: over-long names are rejected without scanning them fully.
        while (at < n && isNameChar(s[at]) && at - start <= limits.maxNameLength)
            ++at;
        return s.substr(start, at - start);
    };
    const auto countNode = [&]() { return ++nodes <= limits.maxNodes; };
    // Registers an element or attribute name. False when the distinct-name budget is exceeded.
    const auto registerName = [&](std::string_view name)
    {
        names.insert(name);
        return names.size() <= limits.maxDistinctNames;
    };

    while (i < n)
    {
        if (s[i] != '<')
        {
            // A text run. Blank runs (indentation) are skipped by the real parser and cost nothing.
            std::size_t len = 0;
            std::size_t end = s.find('<', i);
            if (end == std::string_view::npos)
                end = n;
            const bool blank = std::all_of(s.begin() + static_cast<std::ptrdiff_t>(i),
                                           s.begin() + static_cast<std::ptrdiff_t>(end), isSpace);
            if (!blank)
            {
                if (open.empty())
                    return malformed("Text outside the root element.");
                // juce::XmlDocument decodes references in text; see XmlPrescan.h.
                // (the search is bounded to this run: an unbounded find would rescan the rest of the document for every run)
                const std::string_view run = s.substr(i, end - i);
                for (std::size_t amp = run.find('&'); amp != std::string_view::npos; amp = run.find('&', amp + len))
                {
                    len = referenceLength(s, i + amp);
                    if (len == 0)
                        return malformed("Invalid character reference.");
                }
                if (!countNode())
                    return tooComplex("The score contains too many XML nodes.");
            }
            i = end;
            continue;
        }

        if (startsWith(i, "<!--"))
        {
            const std::size_t end = s.find("-->", i + 4);
            if (end == std::string_view::npos)
                return malformed("Unterminated comment.");
            i = end + 3;
        }
        else if (startsWith(i, "<![CDATA["))
        {
            if (open.empty())
                return malformed("CDATA outside the root element.");
            const std::size_t end = s.find("]]>", i + 9);
            if (end == std::string_view::npos)
                return malformed("Unterminated CDATA section.");
            if (!countNode())
                return tooComplex("The score contains too many XML nodes.");
            i = end + 3;
        }
        else if (startsWith(i, "<?"))
        {
            const std::size_t end = s.find("?>", i + 2);
            if (end == std::string_view::npos)
                return malformed("Unterminated processing instruction.");
            i = end + 2;
        }
        else if (startsWith(i, "<!"))
        {
            return malformed("DTD and entity declarations are not allowed in a score.");
        }
        else if (startsWith(i, "</"))
        {
            std::size_t j = i + 2;
            const auto name = readName(j);
            skipSpace(j);
            if (name.empty() || j >= n || s[j] != '>')
                return malformed("Malformed end tag.");
            if (open.empty() || open.back() != name)
                return malformed("Mismatched end tag.");
            open.pop_back();
            rootClosed = open.empty();
            i = j + 1;
        }
        else
        {
            std::size_t j = i + 1;
            const auto name = readName(j);
            if (name.empty())
                return malformed("Malformed start tag.");
            if (name.size() > limits.maxNameLength)
                return tooComplex("An XML name is too long.");
            if (rootClosed)
                return malformed("More than one root element.");
            rootSeen = true;
            if (!countNode())
                return tooComplex("The score contains too many XML nodes.");
            if (!registerName(name))
                return tooComplex("The score uses too many distinct XML names.");

            bool selfClosing = false;
            int attributes = 0;
            for (;;)
            {
                skipSpace(j);
                if (j >= n)
                    return malformed("Unterminated start tag.");
                const char c = s[j];
                if (c == '>')
                {
                    ++j;
                    break;
                }
                if (c == '/')
                {
                    if (j + 1 >= n || s[j + 1] != '>')
                        return malformed("Malformed start tag.");
                    selfClosing = true;
                    j += 2;
                    break;
                }
                const auto attributeName = readName(j);
                if (attributeName.empty())
                    return malformed("Malformed attribute.");
                if (attributeName.size() > limits.maxNameLength)
                    return tooComplex("An XML name is too long.");
                if (++attributes > limits.maxAttributesPerElement)
                    return tooComplex("An element has too many attributes.");
                if (!registerName(attributeName))
                    return tooComplex("The score uses too many distinct XML names.");
                skipSpace(j);
                if (j >= n || s[j] != '=')
                    return malformed("Attribute without a value.");
                ++j;
                skipSpace(j);
                if (j >= n || (s[j] != '"' && s[j] != '\''))
                    return malformed("Attribute value is not quoted.");
                const char quote = s[j++];
                const std::size_t valueStart = j;
                std::size_t references = 0;
                while (j < n && s[j] != quote && s[j] != '<')
                {
                    if (j - valueStart >= limits.maxAttributeValueBytes)
                        return tooComplex("An attribute value is too long.");
                    if (s[j] == '&')
                    {
                        if (++references > limits.maxReferencesPerAttributeValue)
                            return tooComplex("An attribute value contains too many character references.");
                        const std::size_t len = referenceLength(s, j);
                        if (len == 0)
                            return malformed("Invalid character reference.");
                        j += len;
                        continue;
                    }
                    ++j;
                }
                if (j >= n || s[j] != quote)
                    return malformed("Unterminated attribute value.");
                // A reference is jumped over in one step, so the check inside the loop can be passed by up to a
                // reference length: the written length is checked again here.
                if (j - valueStart > limits.maxAttributeValueBytes)
                    return tooComplex("An attribute value is too long.");
                ++j;
                if (!countNode())
                    return tooComplex("The score contains too many XML nodes.");
            }

            if (selfClosing)
            {
                rootClosed = open.empty();
            }
            else
            {
                open.push_back(name);
                if (static_cast<int>(open.size()) > limits.maxDepth)
                    return tooComplex("The score XML is nested too deeply.");
            }
            i = j;
        }
    }

    if (!open.empty())
        return malformed("Unterminated element.");
    if (!rootSeen)
        return malformed("The document has no root element.");
    return {};
}

} // namespace tss::core
