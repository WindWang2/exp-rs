#pragma once

// secret_locator_store — persistence-time separation of logical identity
// from secret-bearing locators (#2849).
//
// Remote COG / STAC import paths carry presigned URLs whose query strings
// or userinfo embed long-lived credentials (X-Amz-Signature, SAS tokens,
// basic-auth userinfo). Persisting those verbatim into the workspace
// SQLite catalog means every database copy, backup or shared project is a
// credential leak. This store keeps the REAL locator in a user-local
// secure store (0600, inside the per-user config directory — never inside
// the project tree) and persists only a deterministic REDACTED form. The
// redacted form is stable for a given real locator, so catalog dedup on
// canonical_source keeps working.
//
// Redacted form: scheme/host/path and non-secret query parameters are
// preserved for display and debugging; every credential-ish parameter
// value is replaced by the empty marker, userinfo is dropped, and a
// `sicnu-ref` parameter carries the store key. Resolution re-attaches the
// real locator from the store; a missing entry resolves to the redacted
// form unchanged (the open then fails like any expired locator would —
// workspaces moved across machines must re-import secrets, which is the
// intended security posture).

#include <QString>

namespace sicnu::data::secretlocator
{

/// True when the URL carries credential material in userinfo or query
/// (presigning vocabulary: signature/sig/X-Amz-*/token/key/secret/se/sp/sas…).
bool locatorHasEmbeddedSecret( const QString &locator );

/// The deterministic redacted form (identity preserved, secrets replaced,
/// `sicnu-ref` parameter appended). Returns \a locator unchanged when it
/// carries no secret. \a storeKey receives the key the real locator is
/// filed under (empty when nothing was redacted).
QString redactLocator( const QString &locator, QString *storeKey = nullptr );

/// Persist the real locator under \a storeKey inside the secure store
/// (creating it on first use). Returns false when the store cannot be
/// written — the caller must then refuse to persist the row at all rather
/// than dropping the secret on the floor.
bool storeSecret( const QString &storeKey, const QString &realLocator );

/// Reverse of redactLocator: when \a locator carries a `sicnu-ref`
/// parameter and the store holds the entry, returns the real locator;
/// otherwise returns \a locator unchanged.
QString resolveLocator( const QString &locator );

/// Display-grade redaction for logs and feedback (X-EN-03-F07): every
/// credential-ish query value and the userinfo is replaced by `***` —
/// human-readable, NOT resolvable, no store involvement. Applied to any
/// free text that may embed URLs, scanning whitespace-separated tokens;
/// non-URL tokens pass through unchanged.
QString redactLocatorForDisplay( const QString &text );

/// Absolute path of the secure-store file (test support + documentation).
QString secureStorePath();

} // namespace sicnu::data::secretlocator
