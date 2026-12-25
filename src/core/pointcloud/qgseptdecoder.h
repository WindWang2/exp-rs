/***************************************************************************
                         qgseptdecoder.h
                         --------------------
    begin                : October 2020
    copyright            : (C) 2020 by Peter Petrik
    email                : zilolv at gmail dot com
 ***************************************************************************/

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#ifndef QGSEPTDECODER_H
#define QGSEPTDECODER_H


#include "qgspointcloudattribute.h"
#include "qgspointcloudblock.h"

#include <QString>

#define SIP_NO_FILE

///@cond PRIVATE


class QgsPointCloudExpression;
class QgsRectangle;

namespace QgsEptDecoder
{
  std::unique_ptr<QgsPointCloudBlock> decompressBinary(
    const QString &filename,
    const QgsPointCloudAttributeCollection &attributes,
    const QgsPointCloudAttributeCollection &requestedAttributes,
    const QgsVector3D &scale,
    const QgsVector3D &offset,
    QgsPointCloudExpression &filterExpression,
    QgsRectangle &filterRect
  );
  std::unique_ptr<QgsPointCloudBlock> decompressBinary(
    const QByteArray &data,
    const QgsPointCloudAttributeCollection &attributes,
    const QgsPointCloudAttributeCollection &requestedAttributes,
    const QgsVector3D &scale,
    const QgsVector3D &offset,
    QgsPointCloudExpression &filterExpression,
    QgsRectangle &filterRect
  );
  std::unique_ptr<QgsPointCloudBlock> decompressZStandard(
    const QString &filename,
    const QgsPointCloudAttributeCollection &attributes,
    const QgsPointCloudAttributeCollection &requestedAttributes,
    const QgsVector3D &scale,
    const QgsVector3D &offset,
    QgsPointCloudExpression &filterExpression,
    QgsRectangle &filterRect
,
    qsizetype maxOutputBytes = 256LL * 1024 * 1024 ///< strict output ceiling (#2828); pass the hierarchy-derived exact bound when known
  );
  std::unique_ptr<QgsPointCloudBlock> decompressZStandard(
    const QByteArray &data,
    const QgsPointCloudAttributeCollection &attributes,
    const QgsPointCloudAttributeCollection &requestedAttributes,
    const QgsVector3D &scale,
    const QgsVector3D &offset,
    QgsPointCloudExpression &filterExpression,
    QgsRectangle &filterRect
,
    qsizetype maxOutputBytes = 256LL * 1024 * 1024 ///< strict output ceiling (#2828); pass the hierarchy-derived exact bound when known
  );
}; //namespace QgsEptDecoder

///@endcond
#endif // QGSEPTDECODER_H
