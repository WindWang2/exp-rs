/***************************************************************************
    qgsauthorizationsettings.cpp
    ---------------------
    begin                : December 2024
    copyright            : (C) 2024 by Damiano Lombardi
    email                : damiano at opengis.ch
 ***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "qgsauthorizationsettings.h"

#include "qgslogger.h"

#include <QString>

using namespace Qt::StringLiterals;

QgsAuthorizationSettings::QgsAuthorizationSettings( const QString &userName, const QString &password, const QgsHttpHeaders &httpHeaders, const QString &authcfg )
  : mUserName( userName )
  , mPassword( password )
  , mHttpHeaders( httpHeaders )
  , mAuthCfg( authcfg )
{}

namespace
{
  // scheme+host+effective-port — default ports normalize so
  // http://h and http://h:80 compare equal.
  bool sameServiceOrigin( const QUrl &a, const QUrl &b )
  {
    const auto portOf = []( const QUrl &u ) {
      if ( u.port() != -1 )
        return u.port();
      return u.scheme().compare( u"https"_s, Qt::CaseInsensitive ) == 0 ? 443 : 80;
    };
    return a.scheme().compare( b.scheme(), Qt::CaseInsensitive ) == 0
           && a.host().compare( b.host(), Qt::CaseInsensitive ) == 0
           && portOf( a ) == portOf( b );
  }
}

bool QgsAuthorizationSettings::setAuthorization( QNetworkRequest &request ) const
{
  if ( !mReferenceUrl.isEmpty() && !sameServiceOrigin( QUrl( mReferenceUrl ), request.url() ) )
  {
    QgsDebugError( u"authorization suppressed: request origin %1 differs from the service origin the credentials were configured for"_s
                   .arg( request.url().host() ) );
    return true; // not an error — the request proceeds WITHOUT credentials
  }
  if ( !mAuthCfg.isEmpty() ) // must be non-empty value
  {
#ifdef HAVE_AUTH
    return QgsApplication::authManager()->updateNetworkRequest( request, mAuthCfg );
#else
    QgsDebugError( u"Auth manager is not available - cannot update network request for authcfg: %1"_s.arg( mAuthCfg ) );
    return false;
#endif
  }
  else if ( !mUserName.isEmpty() || !mPassword.isEmpty() )
  {
    request.setRawHeader( "Authorization", "Basic " + u"%1:%2"_s.arg( mUserName, mPassword ).toUtf8().toBase64() );
  }

  mHttpHeaders.updateNetworkRequest( request );

  return true;
}

bool QgsAuthorizationSettings::setAuthorizationReply( QNetworkReply *reply ) const
{
  if ( !mAuthCfg.isEmpty() )
  {
    return QgsApplication::authManager()->updateNetworkReply( reply, mAuthCfg );
  }
  return true;
}
