// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "license/LicenseSync.h"

#include "core/license/ByteCodec.h"

namespace tss::license
{

namespace
{

using namespace core::license;

/** The text without any whitespace (a token pasted from an email may be wrapped over several lines). */
std::string withoutWhitespace(std::string_view text)
{
    std::string out;
    for (const char c : text)
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n')
            out += c;
    return out;
}

/** A pasted license token (an offline activation) rather than a key: long and base64url only. */
bool looksLikeToken(const std::string& trimmed)
{
    if (trimmed.size() < 100 || trimmed.size() > kMaxTokenTextLength)
        return false;
    for (const char c : trimmed)
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
            return false;
    return true;
}

} // namespace

LicenseSync::LicenseSync(LicenseManager& m, LicenseTransport& t, std::function<std::int64_t()> clock)
    : manager(m)
    , transport(t)
    , now(std::move(clock))
{
}

juce::var LicenseSync::request(std::initializer_list<std::pair<const char*, juce::var>> fields) const
{
    auto object = std::make_unique<juce::DynamicObject>();
    if (manager.machine())
        object->setProperty("machine", juce::String(toHex(*manager.machine())));
    for (const auto& [name, value] : fields)
        object->setProperty(name, value);
    return juce::var(object.release());
}

LicenseStatus LicenseSync::startup(const std::function<void(const LicenseStatus&)>& evaluated)
{
    auto status = manager.evaluate();
    if (evaluated)
        evaluated(status);
    if (!manager.machine())
        return status;

    if (shouldCheckTrialOnline(status))
    {
        // Also while limited only by a clock that looks set back: a token received now may show that the local clock is
        // right (LicenseManager passes it to evaluateTrial as the confirmed server time). Without an answer nothing
        // changes, and the next start tries again.
        const auto reply = transport.post("/v1/trial", request({}));
        if (reply.kind == ServerReply::Kind::Ok)
        {
            manager.storeTrialToken(reply.body.getProperty("token", {}).toString().toStdString());
            status = manager.status();
        }
    }

    if (status.mode == LicenseMode::Licensed && status.license)
    {
        const auto record = manager.activation();
        // The signed source of the token decides: only an offline token is never re-checked (refreshDue).
        const bool due = record && refreshDue(*status.license, *record, now());
        if (due)
        {
            const auto reply =
                transport.post("/v1/refresh", request({{"credential", juce::String(record->credential)}}));
            if (reply.kind == ServerReply::Kind::Ok)
            {
                const auto state = reply.body.getProperty("status", {}).toString();
                if (state == "active")
                {
                    const auto token = reply.body.getProperty("token", {}).toString().toStdString();
                    // The new token carries the new issue time that the next re-check is counted from. When it does not
                    // verify or cannot be saved, the old token stays and the check is tried again at the next start.
                    manager.storeLicense(token, {record->credentialKind, record->credential});
                }
                else if (state == "inactive")
                {
                    // Refunded, revoked, or this computer was removed (in the customer portal or by the maker).
                    manager.removeLicense();
                }
            }
            status = manager.status();
        }
    }
    return status;
}

LicenseSync::ActionError LicenseSync::fromServerError(const juce::String& code) const
{
    if (code == "not_found")
        return ActionError::NotFound;
    if (code == "limit_reached")
        return ActionError::LimitReached;
    if (code == "revoked")
        return ActionError::Revoked;
    if (code == "rate_limited")
        return ActionError::RateLimited;
    if (code == "invalid_request")
        return ActionError::InvalidInput;
    return ActionError::Unavailable;
}

LicenseSync::ActionError LicenseSync::fromStoreResult(LicenseManager::StoreResult result) const
{
    switch (result)
    {
    case LicenseManager::StoreResult::Stored:
        return ActionError::None;
    case LicenseManager::StoreResult::Rejected:
        return ActionError::Rejected;
    case LicenseManager::StoreResult::NeedsCredential:
        return ActionError::NotOfflineToken;
    case LicenseManager::StoreResult::WriteFailed:
        return ActionError::StorageFailed;
    }
    return ActionError::StorageFailed;
}

LicenseSync::ActionResult LicenseSync::activate(const std::string& input)
{
    ActionResult result;
    if (!manager.machine())
    {
        result.error = ActionError::NoMachineIdentity;
        result.status = manager.status();
        return result;
    }

    if (const auto compact = withoutWhitespace(input); looksLikeToken(compact))
    {
        // Without a credential only an offline token is stored: a token of the server could never be re-checked, so
        // a refund or a deactivation would not reach this computer (LicenseManager::storeLicense).
        result.error = fromStoreResult(manager.storeLicense(compact, LicenseInput{}));
        result.status = manager.status();
        return result;
    }

    const auto credential = classifyLicenseInput(input);
    result.kind = credential.kind;
    if (credential.kind == LicenseInputKind::Invalid)
    {
        result.error = ActionError::InvalidInput;
        result.status = manager.status();
        return result;
    }

    const auto reply = transport.post("/v1/activate", request({{"credential", juce::String(credential.normalized)}}));
    if (reply.kind == ServerReply::Kind::Ok)
    {
        const auto stored =
            manager.storeLicense(reply.body.getProperty("token", {}).toString().toStdString(), credential);
        // A token whose source does not fit the credential that was sent is an answer that should not happen (it is
        // not "an offline code" that the user could fix): the same as a token that does not verify.
        result.error = stored == LicenseManager::StoreResult::NeedsCredential ? ActionError::Rejected
                                                                              : fromStoreResult(stored);
    }
    else if (reply.kind == ServerReply::Kind::Refused)
        result.error = fromServerError(reply.error);
    else
        result.error = ActionError::Unavailable;
    result.status = manager.status();
    return result;
}

LicenseSync::ActionResult LicenseSync::deactivate()
{
    ActionResult result;
    const auto record = manager.activation();
    if (!record || record->licenseToken.empty())
    {
        result.status = manager.status();
        return result;
    }
    result.kind = record->credentialKind;

    // An offline token has no credential: it can only be removed here (the maker frees the computer on the server).
    if (record->credentialKind != LicenseInputKind::Invalid)
    {
        const auto reply =
            transport.post("/v1/deactivate", request({{"credential", juce::String(record->credential)}}));
        // Only an answer of the server counts (it answers ok for a computer it does not know as well).
        if (reply.kind != ServerReply::Kind::Ok)
        {
            result.error =
                reply.kind == ServerReply::Kind::Refused ? fromServerError(reply.error) : ActionError::Unavailable;
            result.status = manager.status();
            return result;
        }
    }
    if (!manager.removeLicense())
        result.error = ActionError::StorageFailed;
    result.status = manager.status();
    return result;
}

} // namespace tss::license
