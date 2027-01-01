// src/agent_ops/secret_redactor.cpp
#include "agent_ops/secret_redactor.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace sicnu::agent_ops {
namespace {

std::string lower(const std::string &s)
{
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

bool keyLooksSecret(const std::string &key)
{
    // #1762 (AS-010): normalize separators before needle matching — the
    // wire carries both "api_key" and "api-key"/"x-api-key" spellings for
    // the same secret slot, and the underscore-only needles let the
    // hyphen forms through unredacted. Insert a separator at camelCase
    // humps too, so accessToken normalizes to access_token.
    std::string normalized;
    normalized.reserve(key.size() + 4);
    for (std::size_t i = 0; i < key.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(key[i]);
        if (c == '-')
        {
            normalized.push_back('_');
            continue;
        }
        if (std::isupper(c) && i > 0 &&
            (std::islower(static_cast<unsigned char>(key[i - 1])) ||
             std::isdigit(static_cast<unsigned char>(key[i - 1]))))
            normalized.push_back('_');
        normalized.push_back(static_cast<char>(std::tolower(c)));
    }
    const std::string k = normalized;
    static const char *needles[] = {
        "password", "passwd", "pwd", "passphrase", "secret", "api_key", "apikey",
        "authorization", "auth_header", "private_key", "access_key",
        "refresh_token", "client_secret", "bearer", "credential", "cookie",
        "set_cookie", "signature",
    };
    for (const char *n : needles)
    {
        if (k.find(n) != std::string::npos)
            return true;
    }
    // "token" is a secret only as a standalone credential slot. Usage and
    // budget metadata (max_tokens, token_count, prompt_tokens, ...) is not a
    // credential and must remain visible in the evidence trace.
    static const char *tokenMetadata[] = {
        "max_tokens", "token_count", "prompt_tokens", "completion_tokens",
        "total_tokens", "tokens_per_second",
    };
    bool tokenMetadataKey = false;
    for (const char *metadata : tokenMetadata)
        tokenMetadataKey = tokenMetadataKey || k == metadata;
    const bool tokenCredential = k == "token" ||
                                 (k.size() > 6 && k.compare(k.size() - 6, 6, "_token") == 0);
    if (!tokenMetadataKey && tokenCredential)
        return true;
    // camelCase accessKey / privateKey lowercases to accesskey / privatekey,
    // which the underscore needles miss. Collapse separators for those two
    // names only so unrelated keys stay visible.
    std::string collapsed;
    collapsed.reserve(k.size());
    for (char c : k)
    {
        if (c != '_')
            collapsed.push_back(c);
    }
    return collapsed.find("accesskey") != std::string::npos ||
           collapsed.find("privatekey") != std::string::npos;
}

/// #1762 (AS-010): secret-shaped VALUES are redacted even under an
/// innocent key — a Bearer header echoed into prose, a leaked OpenSSH
/// private-key block, or a pasted cloud token. Prefix-anchored patterns
/// only: science strings that merely LOOK like high-entropy data (a 16-hex
/// findings digest, a band ratio) must survive redaction untouched, so
/// evidence tracing keeps working.
bool valueLooksSecret(const std::string &s)
{
    if (s.size() < 16)
        return false;
    // AWS access-key ids are exactly 20 uppercase alphanumeric characters;
    // in particular ASIA temporary keys must not make ordinary prose such as
    // "asia-pacific" vanish from an evidence trace.
    const auto awsAccessKeyId = [&s](const char *prefix) {
        if (s.size() != 20 || s.rfind(prefix, 0) != 0)
            return false;
        return std::all_of(s.begin(), s.end(), [](unsigned char c) {
            return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        });
    };
    if (awsAccessKeyId("AKIA") || awsAccessKeyId("ASIA"))
        return true;
    const std::string k = lower(s);
    static const char *prefixes[] = {
        "bearer ", "basic ", "ghp_", "gho_", "ghu_", "ghs_", "ghr_",
        "github_pat_", "sk-", "sk_", "xoxb-", "xoxa-", "xoxp-", "xoxs-",
        "xapp-", "xoxe-", "-----begin openssl private key-----",
        "-----begin private key-----", "-----begin rsa private key-----",
        "-----begin ec private key-----", "-----begin openssh private key-----",
    };
    for (const char *p : prefixes)
    {
        if (k.rfind(p, 0) == 0)
            return true;
    }
    return false;
}

Json::Value redactValue(const Json::Value &in, std::size_t maxChars, bool *anyTruncated,
                        const std::string &parentKey, bool preserveFault)
{
    if (in.isObject())
    {
        Json::Value out(Json::objectValue);
        for (const auto &name : in.getMemberNames())
        {
            if (keyLooksSecret(name))
            {
                out[name] = "[REDACTED]";
                continue;
            }
            // Preserve injected-fault markers exactly (agentbench
            // recovery_quality): the scoring contract reads payload["fault"]
            // as the fault-kind STRING, so only that shape is verbatim. An
            // object/array fault subtree (a report riding along), or a
            // secret-shaped / over-long fault string, still recurses through
            // redaction + budget — a hostile "fault" slot must not smuggle
            // credentials or unbounded bytes past the trace projection.
            if (preserveFault && name == "fault")
            {
                const Json::Value &fault = in[name];
                if (fault.isString())
                {
                    const std::string &s = fault.asString();
                    if (!valueLooksSecret(s) && s.size() <= maxChars)
                    {
                        out[name] = fault;
                        continue;
                    }
                }
                out[name] = redactValue(fault, maxChars, anyTruncated, name,
                                        /*preserveFault=*/true);
                continue;
            }
            out[name] = redactValue(in[name], maxChars, anyTruncated, name,
                                    /*preserveFault=*/true);
        }
        return out;
    }
    if (in.isArray())
    {
        Json::Value out(Json::arrayValue);
        for (const auto &el : in)
            out.append(redactValue(el, maxChars, anyTruncated, parentKey, preserveFault));
        return out;
    }
    if (in.isString())
    {
        const std::string s = in.asString();
        if (valueLooksSecret(s))
        {
            // A secret-shaped value is dropped, not truncated: a truncated
            // prefix can still carry half a credential.
            return Json::Value("[REDACTED]");
        }
        if (s.size() > maxChars)
        {
            if (anyTruncated)
                *anyTruncated = true;
            Json::Value wrapped(Json::objectValue);
            wrapped["truncated"] = true;
            wrapped["original_chars"] = static_cast<Json::UInt64>(s.size());
            wrapped["value"] = s.substr(0, maxChars);
            return wrapped;
        }
        return in;
    }
    return in;
}

} // namespace

bool isSecretKey(const std::string &key)
{
    return keyLooksSecret(key);
}

namespace {

bool startsWithIgnoreCase(const std::string &text, std::size_t pos, const char *prefix)
{
    for (std::size_t i = 0; prefix[i] != '\0'; ++i)
    {
        if (pos + i >= text.size())
            return false;
        const unsigned char got = static_cast<unsigned char>(text[pos + i]);
        const unsigned char want = static_cast<unsigned char>(prefix[i]);
        if (std::tolower(got) != std::tolower(want))
            return false;
    }
    return true;
}

bool isTokenChar(unsigned char c)
{
    return std::isalnum(c) || c == '_' || c == '-' || c == '.' || c == '~' || c == '+' || c == '/' ||
           c == '=';
}

/// Replace one embedded prefix at `pos` when a real token follows. Returns
/// the index to resume from, or `pos` when nothing was consumed.
std::size_t consumeEmbeddedToken(const std::string &text, std::size_t pos, std::string &out)
{
    if (pos > 0 && isTokenChar(static_cast<unsigned char>(text[pos - 1])))
        return pos;
    const char *prefixes[] = {"bearer", "sk-", "sk_"};
    for (const char *prefix : prefixes)
    {
        if (!startsWithIgnoreCase(text, pos, prefix))
            continue;
        std::size_t cursor = pos + std::strlen(prefix);
        if (std::strcmp(prefix, "bearer") == 0)
        {
            if (cursor >= text.size() || !std::isspace(static_cast<unsigned char>(text[cursor])))
                return pos;
            while (cursor < text.size() && std::isspace(static_cast<unsigned char>(text[cursor])))
                ++cursor;
        }
        const std::size_t tokenStart = cursor;
        while (cursor < text.size() && isTokenChar(static_cast<unsigned char>(text[cursor])))
            ++cursor;
        if (cursor - tokenStart < 8)
            return pos;
        out += "[REDACTED]";
        return cursor;
    }
    return pos;
}

} // namespace

std::string redactSecretText(const std::string &text)
{
    if (valueLooksSecret(text))
        return "[REDACTED]";
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();)
    {
        const std::size_t next = consumeEmbeddedToken(text, i, out);
        if (next != i)
        {
            i = next;
            continue;
        }
        out.push_back(text[i]);
        ++i;
    }
    return out;
}

Json::Value redactAndBound(const Json::Value &in, std::size_t maxPayloadChars, bool *anyTruncated)
{
    if (anyTruncated)
        *anyTruncated = false;
    return redactValue(in, maxPayloadChars, anyTruncated, "", true);
}

} // namespace sicnu::agent_ops
