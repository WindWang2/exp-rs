/***************************************************************************
    qgsgcplist.cpp - SICNU .points v2 codec
     --------------------------------------
    Date                 : 2026-06-02 (SICNU port)
 ***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/
#include "qgsgcplist.h"

#include "qgspointxy.h"

#include "durable_file_write.h"

#include <QFile>
#include <QString>
#include <QStringList>
#include <QTextStream>

#include <cmath>

namespace
{

bool finiteGeotransform( const double *gt )
{
  for ( int i = 0; i < 6; ++i )
  {
    if ( !std::isfinite( gt[i] ) )
      return false;
  }
  return true;
}

bool invertibleGeotransform( const double *gt )
{
  if ( !finiteGeotransform( gt ) )
    return false;

  const double det = gt[1] * gt[5] - gt[2] * gt[4];
  if ( !std::isfinite( det ) || det == 0.0 )
    return false;

  // Scale-independent near-degeneracy test: compare the determinant with the
  // product of the two source-pixel basis-vector lengths.
  const double colLen2 = gt[1] * gt[1] + gt[4] * gt[4];
  const double rowLen2 = gt[2] * gt[2] + gt[5] * gt[5];
  if ( colLen2 <= 0.0 || rowLen2 <= 0.0 )
    return false;
  return std::abs( det ) > 1e-12 * std::sqrt( colLen2 * rowLen2 );
}

bool isLegacyHeaderLine( const QString &line )
{
  const QString normalized = line.trimmed().toLower();
  return normalized.startsWith( QStringLiteral( "mapx," ) )
         || normalized.startsWith( QStringLiteral( "mapx\t" ) );
}

} // namespace

bool rsSaveGcpPointsFile( const QString &filePath, const QVector<QgsGcpPoint> &points,
                          const double *sourceGeoTransform )
{
  if ( sourceGeoTransform && !invertibleGeotransform( sourceGeoTransform ) )
    return false;

  // APP-4 (R14-D WP-B): serialize the identical textual format into a buffer,
  // then publish through the shared crash-or-valid authority (temp + fsync +
  // atomic rename + permission preservation + symlink-referent following).
  // The old in-place truncate could silently destroy a manually-picked GCP
  // set on a full disk while returning true.
  QByteArray bytes;
  QTextStream out( &bytes, QIODevice::WriteOnly );
  out << "# QGEOS .points v2\n";
  out << "mapX,mapY,pixelX,pixelY,enable,dX,dY,residual,pointType,crs\n";
  for ( const QgsGcpPoint &p : points )
  {
    double srcX = p.sourcePoint().x();
    double srcY = p.sourcePoint().y();
    if ( sourceGeoTransform )
    {
      const double *gt = sourceGeoTransform;
      const double det = gt[1] * gt[5] - gt[2] * gt[4];
      const double dx = srcX - gt[0];
      const double dy = srcY - gt[3];
      srcX = ( gt[5] * dx - gt[2] * dy ) / det;
      srcY = ( gt[1] * dy - gt[4] * dx ) / det;
    }

    if ( !std::isfinite( srcX ) || !std::isfinite( srcY )
         || !std::isfinite( p.destinationPoint().x() ) || !std::isfinite( p.destinationPoint().y() ) )
      return false;

    // Residuals live in RsGeorefFitResult (ADR 0056); dX,dY,residual are
    // format-compat zeros (the loader never reads them).
    out << QString::number( p.destinationPoint().x(), 'f', 8 ) << ","
        << QString::number( p.destinationPoint().y(), 'f', 8 ) << ","
        << QString::number( srcX, 'f', 6 ) << ","
        << QString::number( -srcY, 'f', 6 ) << ","
        << ( p.isEnabled() ? 1 : 0 ) << ",0,0,0,"
        << p.pointType() << ","
        << p.destinationPointCrs().authid() << "\n";
  }
  out.flush();
#if defined( Q_OS_WIN )
  // The old lane opened the file with QIODevice::Text (LF->CRLF on Windows);
  // keep the published bytes byte-identical to what it produced.
  bytes.replace( '\n', "\r\n" );
#endif
  return sicnu::writeBytesDurably( filePath, bytes ).ok;
}

bool rsLoadGcpPointsFile( const QString &filePath, const QgsCoordinateReferenceSystem &destCrs,
                          QVector<QgsGcpPoint> &pointsOut,
                          const double *sourceGeoTransform )
{
  if ( sourceGeoTransform && !invertibleGeotransform( sourceGeoTransform ) )
    return false;

  QFile pointFile( filePath );
  if ( !pointFile.open( QIODevice::ReadOnly | QIODevice::Text ) )
    return false;

  pointsOut.clear();

  QTextStream in( &pointFile );
  bool v2 = false;
  int dataRows = 0;
  int skippedLines = 0;

  const auto parseDataLine = [&]( const QString &rawLine ) {
    const QString line = rawLine.trimmed();
    if ( line.isEmpty() )
      return;

    ++dataRows;
    const QStringList cols = line.contains( ',' ) ? line.split( ',' ) : line.split( '\t' );
    if ( cols.size() < 5 )
    {
      ++skippedLines;
      return;
    }

    bool mapXOk = false;
    bool mapYOk = false;
    bool pixelXOk = false;
    bool pixelYOk = false;
    bool enabledOk = false;
    const double mx = cols[0].toDouble( &mapXOk );
    const double my = cols[1].toDouble( &mapYOk );
    const double px = cols[2].toDouble( &pixelXOk );
    const double storedPixelY = cols[3].toDouble( &pixelYOk );
    const double py = -storedPixelY; // pixelY stored negated
    const int enabledFlag = cols[4].toInt( &enabledOk );
    // A failed conversion is 0, which would invent a GCP at the origin.
    // enabled == 0 is a real disabled point and must still load. NaN/Inf are
    // successful QString conversions but are not valid GCP coordinates.
    if ( !mapXOk || !mapYOk || !pixelXOk || !pixelYOk || !enabledOk
         || !std::isfinite( mx ) || !std::isfinite( my )
         || !std::isfinite( px ) || !std::isfinite( storedPixelY ) || !std::isfinite( py ) )
    {
      ++skippedLines;
      return;
    }

    const bool enabled = enabledFlag != 0;
    const QString type = ( v2 && cols.size() >= 9 ) ? cols[8] : QString();
    // Optional 10th column carries the destination CRS authid (ADR 0056).
    // Files written before the column existed fall back to destCrs.
    QgsCoordinateReferenceSystem pointCrs = destCrs;
    if ( v2 && cols.size() >= 10 )
    {
      const QgsCoordinateReferenceSystem fileCrs( cols[9] );
      if ( fileCrs.isValid() )
        pointCrs = fileCrs;
    }

    double srcX = px;
    double srcY = py;
    if ( sourceGeoTransform )
    {
      const double *gt = sourceGeoTransform;
      srcX = gt[0] + px * gt[1] + py * gt[2];
      srcY = gt[3] + px * gt[4] + py * gt[5];
    }
    if ( !std::isfinite( srcX ) || !std::isfinite( srcY ) )
    {
      ++skippedLines;
      return;
    }

    QgsGcpPoint p( QgsPointXY( srcX, srcY ), QgsPointXY( mx, my ), pointCrs, enabled );
    p.setPointType( type );
    pointsOut.append( p );
  };

  const QString first = in.readLine();
  if ( first.isNull() )
    return false;

  if ( first.startsWith( "# QGEOS .points v2" ) )
  {
    v2 = true;
    const QString header = in.readLine();
    if ( header.isNull() || !header.trimmed().startsWith( QStringLiteral( "mapX," ) ) )
      return false;
  }
  else if ( !isLegacyHeaderLine( first ) )
  {
    // Legacy v1 files in the wild exist both with and without the column
    // header. Parse the first line when it is data instead of discarding it.
    parseDataLine( first );
  }

  while ( !in.atEnd() )
    parseDataLine( in.readLine() );

  if ( skippedLines > 0 || ( dataRows > 0 && pointsOut.isEmpty() ) )
  {
    // Never present a manually corrupted file as a successfully loaded subset.
    pointsOut.clear();
    return false;
  }

  return true;
}
