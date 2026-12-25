/***************************************************************************
  geospatial/util/url_redaction.cpp — the single URL redaction entry point.
  ---------------------------
  Begin                : 2026-12
  Copyright            : (C) 2026 SICNU GEO RS

  The redaction logic itself lives in resource_uri.cpp (display(),
  redactQuery, redactUserinfo, redactEmbeddedCredentials) so there is exactly
  one implementation for every consumer (#2776/#2849/#2850). This TU exists
  so the entry point has a compiled home and tests can link it explicitly.
 ***************************************************************************/

#include "geospatial/util/url_redaction.h"

namespace sicnu::url
{

// redact() is a header-inline delegate to ResourceUri::display(); nothing to
// compile beyond this anchor symbol so the TU is not empty.
const char *redactionImplementationHome()
{
  return "geospatial/util/resource_uri.cpp";
}

} // namespace sicnu::url
