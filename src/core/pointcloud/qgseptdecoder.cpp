/***************************************************************************
                         qgspointcloudrenderer.cpp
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

#include "qgseptdecoder.h"

#include <zstd.h>

#include "qgslazdecoder.h"
#include "qgspointcloudattribute.h"
#include "qgspointcloudexpression.h"
#include "qgsrectangle.h"
#include "qgsvector3d.h"

#include <QFile>
#include <QString>

using namespace Qt::StringLiterals;

///@cond PRIVATE

std::unique_ptr<QgsPointCloudBlock> decompressBinary_(
  const QByteArray &dataUncompressed,
  const QgsPointCloudAttributeCollection &attributes,
  const QgsPointCloudAttributeCollection &requestedAttributes,
  const QgsVector3D &scale,
  const QgsVector3D &offset,
  QgsPointCloudExpression &filterExpression,
  QgsRectangle &filterRect
)
{
  const std::size_t pointRecordSize = attributes.pointRecordSize();
  const std::size_t requestedPointRecordSize = requestedAttributes.pointRecordSize();
  const int count = dataUncompressed.size() / pointRecordSize;
  QByteArray data;
  data.resize( requestedPointRecordSize * count );
  char *destinationBuffer = data.data();
  const char *s = dataUncompressed.data();

  const QVector<QgsPointCloudAttribute> requestedAttributesVector = requestedAttributes.attributes();

  // calculate input attributes and offsets once in advance

  struct AttributeData
  {
      AttributeData( int inputOffset, int inputSize, QgsPointCloudAttribute::DataType inputType, int requestedSize, QgsPointCloudAttribute::DataType requestedType )
        : inputOffset( inputOffset )
        , inputSize( inputSize )
        , inputType( inputType )
        , requestedSize( requestedSize )
        , requestedType( requestedType )
      {}

      int inputOffset;
      int inputSize;
      QgsPointCloudAttribute::DataType inputType;
      int requestedSize;
      QgsPointCloudAttribute::DataType requestedType;
  };

  std::vector< AttributeData > attributeData;
  attributeData.reserve( requestedAttributesVector.size() );
  for ( const QgsPointCloudAttribute &requestedAttribute : requestedAttributesVector )
  {
    int inputAttributeOffset;
    const QgsPointCloudAttribute *inputAttribute = attributes.find( requestedAttribute.name(), inputAttributeOffset );
    if ( !inputAttribute )
    {
      return nullptr;
    }
    attributeData.emplace_back( AttributeData( inputAttributeOffset, inputAttribute->size(), inputAttribute->type(), requestedAttribute.size(), requestedAttribute.type() ) );
  }

  int skippedPoints = 0;
  auto block = std::make_unique< QgsPointCloudBlock >( count, requestedAttributes, data, scale, offset );

  const bool filterIsValid = filterExpression.isValid();
  if ( !filterExpression.prepare( block.get() ) && filterIsValid )
  {
    // skip processing if the expression cannot be prepared
    block->setPointCount( 0 );
    return block;
  }

  int xAttributeOffset, yAttributeOffset;
  const QgsPointCloudAttribute *attributeX = nullptr;
  const QgsPointCloudAttribute *attributeY = nullptr;
  const bool hasFilterRect = !filterRect.isEmpty();
  if ( hasFilterRect )
  {
    attributeX = requestedAttributes.find( "X"_L1, xAttributeOffset );
    attributeY = requestedAttributes.find( "Y"_L1, yAttributeOffset );
    filterRect.setXMinimum( ( filterRect.xMinimum() - offset.x() ) / scale.x() );
    filterRect.setXMaximum( ( filterRect.xMaximum() - offset.x() ) / scale.x() );
    filterRect.setYMinimum( ( filterRect.yMinimum() - offset.y() ) / scale.y() );
    filterRect.setYMaximum( ( filterRect.yMaximum() - offset.y() ) / scale.y() );
  }

  // now loop through points
  size_t outputOffset = 0;
  for ( int i = 0; i < count; ++i )
  {
    for ( const AttributeData &attribute : attributeData )
    {
      lazSerialize_( destinationBuffer, outputOffset, attribute.requestedType, s, attribute.inputType, attribute.inputSize, i * pointRecordSize + attribute.inputOffset );

      outputOffset += attribute.requestedSize;
    }

    // check if point needs to be filtered out
    bool skipThisPoint = false;
    if ( hasFilterRect && attributeX && attributeY )
    {
      const double x = attributeX->convertValueToDouble( destinationBuffer + outputOffset - requestedPointRecordSize + xAttributeOffset );
      const double y = attributeY->convertValueToDouble( destinationBuffer + outputOffset - requestedPointRecordSize + yAttributeOffset );
      if ( !filterRect.contains( x, y ) )
        skipThisPoint = true;
    }
    if ( !skipThisPoint && filterIsValid )
    {
      // we're always evaluating the last written point in the buffer
      double eval = filterExpression.evaluate( i - skippedPoints );
      if ( !eval || std::isnan( eval ) )
        skipThisPoint = true;
    }
    if ( skipThisPoint )
    {
      // if the point is filtered out, rewind the offset so the next point is written over it
      outputOffset -= requestedPointRecordSize;
      ++skippedPoints;
    }
  }
  block->setPointCount( count - skippedPoints );
  return block;
}

std::unique_ptr<QgsPointCloudBlock> QgsEptDecoder::decompressBinary(
  const QString &filename,
  const QgsPointCloudAttributeCollection &attributes,
  const QgsPointCloudAttributeCollection &requestedAttributes,
  const QgsVector3D &scale,
  const QgsVector3D &offset,
  QgsPointCloudExpression &filterExpression,
  QgsRectangle &filterRect
)
{
  if ( !QFile::exists( filename ) )
    return nullptr;

  QFile f( filename );
  const bool r = f.open( QIODevice::ReadOnly );
  if ( !r )
    return nullptr;

  const QByteArray dataUncompressed = f.read( f.size() );
  return decompressBinary_( dataUncompressed, attributes, requestedAttributes, scale, offset, filterExpression, filterRect );
}

std::unique_ptr<QgsPointCloudBlock> QgsEptDecoder::decompressBinary(
  const QByteArray &data,
  const QgsPointCloudAttributeCollection &attributes,
  const QgsPointCloudAttributeCollection &requestedAttributes,
  const QgsVector3D &scale,
  const QgsVector3D &offset,
  QgsPointCloudExpression &filterExpression,
  QgsRectangle &filterRect
)
{
  return decompressBinary_( data, attributes, requestedAttributes, scale, offset, filterExpression, filterRect );
}

/* *************************************************************************************** */

// #2828: strict output ceiling for zstd frame decoding. A hostile or
// corrupt high-ratio frame otherwise grows the process without bound — the
// input can be a few KB while the output is gigabytes. Legitimate EPT nodes
// are single-digit MiB (spec guidance is ~100k points/node), so 256 MiB is
// generous headroom; callers that know the node's hierarchy point count
// pass the exact tighter bound instead.
constexpr qsizetype kEptZstdDefaultMaxOutputBytes = 256LL * 1024 * 1024;

QByteArray decompressZtdStream( const QByteArray &dataCompressed, qsizetype maxOutputBytes = kEptZstdDefaultMaxOutputBytes )
{
  if ( dataCompressed.isEmpty() )
    return QByteArray();

  QByteArray dataUncompressed;
  ZSTD_DStream *strm = ZSTD_createDStream();
  if ( !strm )
    return QByteArray();

  size_t ret = ZSTD_initDStream( strm );
  if ( ZSTD_isError( ret ) )
  {
    ZSTD_freeDStream( strm );
    return QByteArray();
  }

  ZSTD_inBuffer inBuf;
  inBuf.src = reinterpret_cast<const void *>( dataCompressed.constData() );
  inBuf.size = static_cast<size_t>( dataCompressed.size() );
  inBuf.pos = 0;

  constexpr size_t chunkSize = 65536;
  QByteArray chunk( static_cast<qsizetype>( chunkSize ), Qt::Initialization::Uninitialized );
  ret = 0;
  while ( inBuf.pos < inBuf.size )
  {
    ZSTD_outBuffer outBuf { reinterpret_cast<void *>( chunk.data() ), chunkSize, 0 };
    const size_t inputPosBefore = inBuf.pos;
    ret = ZSTD_decompressStream( strm, &outBuf, &inBuf );
    if ( ZSTD_isError( ret ) )
    {
      ZSTD_freeDStream( strm );
      return QByteArray();
    }

    if ( outBuf.pos > 0 )
    {
      if ( dataUncompressed.size() + static_cast<qsizetype>( outBuf.pos ) > maxOutputBytes )
      {
        // Decompression bomb refused (#2828): output beyond the strict
        // ceiling is never a legitimate node.
        ZSTD_freeDStream( strm );
        return QByteArray();
      }
      dataUncompressed.append( chunk.constData(), static_cast<qsizetype>( outBuf.pos ) );
    }

    if ( outBuf.pos == 0 && inBuf.pos == inputPosBefore )
    {
      ZSTD_freeDStream( strm );
      return QByteArray();
    }
  }

  ZSTD_freeDStream( strm );
  if ( ret != 0 )
    return QByteArray(); // truncated final frame

  return dataUncompressed;
}

std::unique_ptr<QgsPointCloudBlock> QgsEptDecoder::decompressZStandard(
  const QString &filename,
  const QgsPointCloudAttributeCollection &attributes,
  const QgsPointCloudAttributeCollection &requestedAttributes,
  const QgsVector3D &scale,
  const QgsVector3D &offset,
  QgsPointCloudExpression &filterExpression,
  QgsRectangle &filterRect
,
  qsizetype maxOutputBytes)
{
  if ( !QFile::exists( filename ) )
    return nullptr;

  QFile f( filename );
  const bool r = f.open( QIODevice::ReadOnly );
  if ( !r )
    return nullptr;

  const QByteArray dataCompressed = f.readAll();
  const QByteArray dataUncompressed = decompressZtdStream( dataCompressed, maxOutputBytes );
  return decompressBinary_( dataUncompressed, attributes, requestedAttributes, scale, offset, filterExpression, filterRect );
}

std::unique_ptr<QgsPointCloudBlock> QgsEptDecoder::decompressZStandard(
  const QByteArray &data,
  const QgsPointCloudAttributeCollection &attributes,
  const QgsPointCloudAttributeCollection &requestedAttributes,
  const QgsVector3D &scale,
  const QgsVector3D &offset,
  QgsPointCloudExpression &filterExpression,
  QgsRectangle &filterRect
,
  qsizetype maxOutputBytes)
{
  const QByteArray dataUncompressed = decompressZtdStream( data, maxOutputBytes );
  return decompressBinary_( dataUncompressed, attributes, requestedAttributes, scale, offset, filterExpression, filterRect );
}

/* *************************************************************************************** */

///@endcond
