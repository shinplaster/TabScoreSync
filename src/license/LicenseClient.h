// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <memory>

namespace tss::license
{

/** What the license server answered. */
struct ServerReply
{
    enum class Kind
    {
        Ok,         // HTTP 2xx with {"ok": true, ...}
        Refused,    // the server answered with {"ok": false, "error": <code>} (not found, limit reached, ...)
        Unavailable // no usable answer: no network, timeout, server or Polar outage (503), anything unexpected
    };
    Kind kind = Kind::Unavailable;
    juce::String error; // the server's error code when Refused
    juce::var body;     // the JSON object when Ok
};

/** Sends one JSON request to the license server. Called on a background thread; may block for a few seconds. */
class LicenseTransport
{
public:
    virtual ~LicenseTransport() = default;
    virtual ServerReply post(const juce::String& path, const juce::var& body) = 0;
    /** Ends a request in flight at once (from any thread) and makes later requests fail. */
    virtual void cancel()
    {
    }
};

/**
 * HTTPS POST with juce::WebInputStream (WinINet on Windows, NSURLSession on macOS). `timeoutMs` is the timeout of the
 * connection and of each silent wait; the answer is dropped when it is larger than 64 KiB or still arriving after three
 * times `timeoutMs` (checked between reads, so a server that trickles bytes can hold the request longer). cancel() ends
 * a request in flight at once (the app or the plugin shuts down). Never throws.
 */
std::unique_ptr<LicenseTransport> makeHttpTransport(const juce::String& baseUrl, int timeoutMs = 5000);

/** Parses a response body (used by the HTTP transport and the tests). */
ServerReply parseServerReply(int httpStatus, const juce::String& text);

} // namespace tss::license
