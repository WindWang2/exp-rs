/***************************************************************************
    qgsauthorizationsettings.h
    ---------------------
    begin                : February 2016
    copyright            : (C) 2016 by Even Rouault
    email                : even.rouault at spatialys.com
 ***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#ifndef QGSAUTHORIZATIONSETTINGS_H
#define QGSAUTHORIZATIONSETTINGS_H

#include "qgsapplication.h"
#include "qgsauthmanager.h"
#include "qgshttpheaders.h"

#include <QNetworkReply>
#include <QNetworkRequest>
#include <QString>

#define SIP_NO_FILE

/**
 * \ingroup core
 * \class QgsAuthorizationSettings
 * \brief Utility class that contains authorization information.
 * \since QGIS 3.42
 */
class CORE_EXPORT QgsAuthorizationSettings
{
  public:
    //! Constructor for QgsAuthorizationSettings.
    QgsAuthorizationSettings( const QString &userName = QString(), const QString &password = QString(), const QgsHttpHeaders &httpHeaders = QgsHttpHeaders(), const QString &authcfg = QString() );

    //! Update authorization for request
    bool setAuthorization( QNetworkRequest &request ) const;

    //! Update authorization for reply
    bool setAuthorizationReply( QNetworkReply *reply ) const;

    //! Username for basic http authentication
    QString mUserName;

    //! Password for basic http authentication
    QString mPassword;

    //! headers for http requests
    QgsHttpHeaders mHttpHeaders;

    //! Authentication configuration ID
    QString mAuthCfg;

    //! Reference service URL the credentials are scoped to. When non-empty,
    //! setAuthorization refuses to attach ANY credential material (authcfg,
    //! basic, auth headers) to a request whose origin differs — credentials
    //! configured for one service must never follow untrusted redirect or
    //! capabilities-derived URLs onto foreign origins (second-order SSRF
    //! credential leak). Empty preserves the historical attach-everywhere
    //! behavior for non-service-scoped consumers.
    QString mReferenceUrl;
};

#endif // QGSAUTHORIZATIONSETTINGS_H
