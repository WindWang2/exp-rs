#include "source_descriptor.h"

#include <utility>

namespace sicnu::data
{

SourceKey::SourceKey( QString providerKey,
                      QString canonicalSource,
                      QString subdataset,
                      QMap<QString, QString> dataOptions,
                      QString authConfigId )
  : m_providerKey( std::move( providerKey ) )
  , m_canonicalSource( std::move( canonicalSource ) )
  , m_subdataset( std::move( subdataset ) )
  , m_dataOptions( std::move( dataOptions ) )
  , m_authConfigId( std::move( authConfigId ) )
{
}

SourceKey SourceDescriptor::sourceKey() const
{
  // X-EN-06-F15 (ADR 0224): descriptors without an auth binding keep the
  // legacy URL-level identity (an empty auth id compares equal on both
  // sides); auth-bearing descriptors split by credential identity.
  return SourceKey( providerKey, canonicalSource, subdataset, dataOptions,
                    authConfigId.isEmpty() ? QString() : authConfigId );
}

} // namespace sicnu::data
