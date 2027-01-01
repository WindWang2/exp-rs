// src/agent_ops/secret_redactor.h
#pragma once

#include <json/json.h>
#include <string>

namespace sicnu::agent_ops {

/// Keys whose values are replaced with "[REDACTED]" (case-insensitive match
/// on the key name). Passwords, tokens, API keys, Authorization headers, etc.
bool isSecretKey(const std::string &key);

/// Deep-copy `in`, redact secret keys, truncate oversized string payloads
/// (sets sibling flags truncated=true, original_chars=N). Preserves
/// `payload.fault` markers untouched for agentbench recovery_quality.
Json::Value redactAndBound(const Json::Value &in, std::size_t maxPayloadChars,
                            bool *anyTruncated = nullptr);

/// Redact one string without truncating or logging it. A whole value that
/// already looks like a secret becomes "[REDACTED]"; Bearer, sk- and sk_
/// tokens embedded in longer text are replaced in place.
std::string redactSecretText(const std::string &text);

} // namespace sicnu::agent_ops
