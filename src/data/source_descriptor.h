#pragma once

#include <QMap>
#include <QString>

namespace sicnu::data
{

class SourceKey
{
  public:
    friend bool operator==( const SourceKey &, const SourceKey & ) = default;

  private:
    friend struct SourceDescriptor;

    // X-EN-06-F15 (ADR 0224): the auth binding joins the identity ONLY when
    // non-empty — descriptors without one keep the legacy URL-level identity
    // (already-persisted auth-less data is unaffected, no migration), while
    // auth-bearing descriptors split by credential identity.
    SourceKey( QString providerKey,
               QString canonicalSource,
               QString subdataset,
               QMap<QString, QString> dataOptions,
               QString authConfigId = QString() );

    QString m_providerKey;
    QString m_canonicalSource;
    QString m_subdataset;
    QMap<QString, QString> m_dataOptions;
    QString m_authConfigId;
};

struct SourceDescriptor
{
  QString providerKey;
  QString canonicalSource;
  QString subdataset;
  QMap<QString, QString> dataOptions;
  QString authConfigId;

  SourceKey sourceKey() const;
};

} // namespace sicnu::data
