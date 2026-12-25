/***************************************************************************
  geospatial/util/url_redaction.h — the single URL redaction entry point.
  ---------------------------
  Begin                : 2026-12
  Copyright            : (C) 2026 SICNU GEO RS

  One thin, Qt-free alias over ResourceUri's display() contract (#776, and
  the #2850 report-export fix): keep scheme, host and path readable, mask
  userinfo (user:pass → user:***, token-only → ***) and credential-shaped
  query values (X-Amz-Signature=… → X-Amz-Signature=***). Every output that
  can leave the process — tool/CLI JSON, persisted canonical sources,
  governance stores, reproduction bundles, reports, logs — must render URLs
  through this helper (OCR P1 #2776/#2849). Local paths pass through
  byte-for-byte: redaction only ever touches URL forms.
 ***************************************************************************/

#ifndef SICNU_GEOSPATIAL_URL_REDACTION_H
#define SICNU_GEOSPATIAL_URL_REDACTION_H

#include "geospatial/util/resource_uri.h"

#include <string>

namespace sicnu::url
{

/// Redacted display form of a source string. Delegates to
/// ResourceUri::parse(value).display() — the one redaction implementation
/// (structured RemoteHttp branch, embedded VSI payloads, and the uniform
/// credential pass for s3://, gs://, /vsis3/ and other spellings).
inline std::string redact( const std::string &value )
{
  return sicnu::geo::ResourceUri::parse( value ).display();
}

} // namespace sicnu::url

#endif // SICNU_GEOSPATIAL_URL_REDACTION_H
