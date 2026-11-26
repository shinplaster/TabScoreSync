// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "license/LicenseClient.h"

#include <mutex>

namespace tss::license
{

namespace
{

/** Responses are tiny; anything larger is not from our server. */
constexpr int kMaxResponseBytes = 64 * 1024;

class HttpTransport final : public LicenseTransport
{
public:
    HttpTransport(juce::String base, int timeout)
        : baseUrl(std::move(base))
        , timeoutMs(timeout)
    {
    }

    ServerReply post(const juce::String& path, const juce::var& body) override
    {
        try
        {
            const auto url = juce::URL(baseUrl + path).withPOSTData(juce::JSON::toString(body, true));
            auto stream = std::make_shared<juce::WebInputStream>(url, true);
            stream->withExtraHeaders("Content-Type: application/json")
                .withConnectionTimeout(timeoutMs)
                .withNumRedirectsToFollow(0);
            {
                std::lock_guard guard(mutex);
                if (cancelled)
                    return {};
                current = stream;
            }
            const auto clear = [this]
            {
                std::lock_guard guard(mutex);
                current.reset();
            };

            if (!stream->connect(nullptr))
            {
                clear();
                return {};
            }
            const int status = stream->getStatusCode();
            // Read with an overall deadline as well: a server that trickles bytes must not hold the thread.
            const auto deadline = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(3 * timeoutMs);
            juce::MemoryOutputStream data;
            char buffer[4096];
            while (!stream->isExhausted())
            {
                const int read = stream->read(buffer, sizeof(buffer));
                if (read <= 0)
                    break;
                data.write(buffer, static_cast<size_t>(read));
                if (data.getDataSize() > static_cast<size_t>(kMaxResponseBytes) ||
                    juce::Time::getMillisecondCounter() > deadline)
                {
                    clear();
                    return {};
                }
            }
            clear();
            if (isCancelled())
                return {};
            return parseServerReply(status, data.toString());
        }
        catch (...)
        {
            return {};
        }
    }

    void cancel() override
    {
        std::shared_ptr<juce::WebInputStream> stream;
        {
            std::lock_guard guard(mutex);
            cancelled = true;
            stream = current;
        }
        // WebInputStream::cancel may be called from another thread: it closes the connection, so a blocked
        // connect() or read() returns at once.
        if (stream != nullptr)
            stream->cancel();
    }

private:
    bool isCancelled()
    {
        std::lock_guard guard(mutex);
        return cancelled;
    }

    juce::String baseUrl;
    int timeoutMs;
    std::mutex mutex;
    std::shared_ptr<juce::WebInputStream> current;
    bool cancelled = false;
};

} // namespace

std::unique_ptr<LicenseTransport> makeHttpTransport(const juce::String& baseUrl, int timeoutMs)
{
    return std::make_unique<HttpTransport>(baseUrl, timeoutMs);
}

ServerReply parseServerReply(int httpStatus, const juce::String& text)
{
    ServerReply reply;
    juce::var json;
    if (!juce::JSON::parse(text, json).wasOk() || !json.isObject())
        return reply; // Unavailable
    if (httpStatus >= 200 && httpStatus < 300 && static_cast<bool>(json.getProperty("ok", false)))
    {
        reply.kind = ServerReply::Kind::Ok;
        reply.body = json;
        return reply;
    }
    const auto error = json.getProperty("error", {}).toString();
    // 5xx (an outage, Polar unreachable) and malformed refusals change nothing in the app.
    if (httpStatus >= 400 && httpStatus < 500 && error.isNotEmpty())
    {
        reply.kind = ServerReply::Kind::Refused;
        reply.error = error;
    }
    return reply;
}

} // namespace tss::license
