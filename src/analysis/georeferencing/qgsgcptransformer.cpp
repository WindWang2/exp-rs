/***************************************************************************
    qgsgcptransformer.cpp
     --------------------------------------
    Date                 : 18-Feb-2009
    Copyright            : (c) 2009 by Manuel Massing
    Email                : m.massing at warped-space.de
 ***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "qgsgcptransformer.h"
#include "sicnu_logging.h"

#include <cassert>
#include <cmath>
#include <gdal.h>
#include <gdal_alg.h>
#include <limits>

#include "qgsleastsquares.h"
#include "qgsrpcgcptransformer.h"

#include "moc_qgsgcptransformer.cpp"

bool QgsGcpTransformerInterface::transform( double &x, double &y, bool inverseTransform ) const
{
  GDALTransformerFunc t = GDALTransformer();
  // Fail if no transformer function was returned
  if ( !t )
    return false;

  double z = 0.0;
  int success = 0;

  // Call GDAL transform function
  ( *t )( GDALTransformerArgs(), inverseTransform ? 1 : 0, 1, &x, &y, &z, &success );
  if ( !success )
    return false;

  return true;
}

QString QgsGcpTransformerInterface::methodToString( QgsGcpTransformerInterface::TransformMethod method )
{
  switch ( method )
  {
    case QgsGcpTransformerInterface::TransformMethod::Linear:
      return QObject::tr( "Linear" );
    case QgsGcpTransformerInterface::TransformMethod::Helmert:
      return QObject::tr( "Helmert" );
    case QgsGcpTransformerInterface::TransformMethod::PolynomialOrder1:
      return QObject::tr( "Polynomial 1" );
    case QgsGcpTransformerInterface::TransformMethod::PolynomialOrder2:
      return QObject::tr( "Polynomial 2" );
    case QgsGcpTransformerInterface::TransformMethod::PolynomialOrder3:
      return QObject::tr( "Polynomial 3" );
    case QgsGcpTransformerInterface::TransformMethod::ThinPlateSpline:
      return QObject::tr( "Thin Plate Spline (TPS)" );
    case QgsGcpTransformerInterface::TransformMethod::Projective:
      return QObject::tr( "Projective" );
    case QgsGcpTransformerInterface::TransformMethod::RpcPhysical:
      return QObject::tr( "RPC Physical (RFM)" );
    default:
      return QObject::tr( "Not set" );
  }
}

std::unique_ptr<QgsGcpTransformerInterface> QgsGcpTransformerInterface::create( QgsGcpTransformerInterface::TransformMethod method )
{
  switch ( method )
  {
    case TransformMethod::Linear:
      return std::make_unique<QgsLinearGeorefTransform>();
    case TransformMethod::Helmert:
      return std::make_unique<QgsHelmertGeorefTransform>();
    case TransformMethod::PolynomialOrder1:
      return std::make_unique<QgsGDALGeorefTransform>( false, 1 );
    case TransformMethod::PolynomialOrder2:
      return std::make_unique<QgsGDALGeorefTransform>( false, 2 );
    case TransformMethod::PolynomialOrder3:
      return std::make_unique<QgsGDALGeorefTransform>( false, 3 );
    case TransformMethod::ThinPlateSpline:
      return std::make_unique<QgsGDALGeorefTransform>( true, 0 );
    case TransformMethod::Projective:
      return std::make_unique<QgsProjectiveGeorefTransform>();
    case TransformMethod::RpcPhysical:
      return std::make_unique<QgsRpcGcpTransformer>();
    default:
      return nullptr;
  }
}

std::unique_ptr<QgsGcpTransformerInterface> QgsGcpTransformerInterface::createFromParameters(
  QgsGcpTransformerInterface::TransformMethod method, const QVector<QgsPointXY> &sourceCoordinates, const QVector<QgsPointXY> &destinationCoordinates
)
{
  SICNU_LOG_INFO( SicnuLogTags::Georeferencing, QString( "Creating transformer: method=%1, GCPs=%2" )
      .arg( methodToString( method ) ).arg( sourceCoordinates.size() ) );

  std::unique_ptr<QgsGcpTransformerInterface> transformer = create( method );
  if ( !transformer )
  {
    SICNU_LOG_ERROR( SicnuLogTags::Georeferencing, "Failed to create transformer for method" );
    return nullptr;
  }

  if ( !transformer->updateParametersFromGcps( sourceCoordinates, destinationCoordinates ) )
  {
    SICNU_LOG_ERROR( SicnuLogTags::Georeferencing, "Failed to update transformer parameters from GCPs" );
    return nullptr;
  }

  SICNU_LOG_SUCCESS( SicnuLogTags::Georeferencing, "Transformer created successfully" );
  return transformer;
}


//
// QgsLinearGeorefTransform
//

bool QgsLinearGeorefTransform::getOriginScale( QgsPointXY &origin, double &scaleX, double &scaleY ) const
{
  origin = mParameters.origin;
  scaleX = mParameters.scaleX;
  scaleY = mParameters.scaleY;
  return true;
}

std::unique_ptr<QgsGcpTransformerInterface> QgsLinearGeorefTransform::clone() const
{
  auto res = std::make_unique<QgsLinearGeorefTransform>();
  res->mParameters = mParameters;
  return res;
}

bool QgsLinearGeorefTransform::updateParametersFromGcps( const QVector<QgsPointXY> &sourceCoordinates, const QVector<QgsPointXY> &destinationCoordinates, bool invertYAxis )
{
  if ( sourceCoordinates.size() != destinationCoordinates.size() )
    return false;
  if ( destinationCoordinates.size() < minimumGcpCount() )
    return false;

  mParameters.invertYAxis = invertYAxis;
  try
  {
    QgsLeastSquares::linear( sourceCoordinates, destinationCoordinates, mParameters.origin, mParameters.scaleX, mParameters.scaleY );
  }
  catch ( const std::exception & )
  {
    return false;
  }
  return true;
}

int QgsLinearGeorefTransform::minimumGcpCount() const
{
  return 2;
}

GDALTransformerFunc QgsLinearGeorefTransform::GDALTransformer() const
{
  return QgsLinearGeorefTransform::linearTransform;
}

void *QgsLinearGeorefTransform::GDALTransformerArgs() const
{
  return ( void * ) &mParameters;
}

QgsGcpTransformerInterface::TransformMethod QgsLinearGeorefTransform::method() const
{
  return TransformMethod::Linear;
}

int QgsLinearGeorefTransform::linearTransform( void *pTransformerArg, int bDstToSrc, int nPointCount, double *x, double *y, double *z, int *panSuccess )
{
  Q_UNUSED( z )
  LinearParameters *t = static_cast<LinearParameters *>( pTransformerArg );
  if ( !t )
    return false;

  if ( !bDstToSrc )
  {
    for ( int i = 0; i < nPointCount; ++i )
    {
      x[i] = x[i] * t->scaleX + t->origin.x();
      y[i] = ( t->invertYAxis ? -1 : 1 ) * y[i] * t->scaleY + t->origin.y();
      panSuccess[i] = true;
    }
  }
  else
  {
    // Guard against division by zero
    if ( std::fabs( t->scaleX ) < std::numeric_limits<double>::epsilon() || std::fabs( t->scaleY ) < std::numeric_limits<double>::epsilon() )
    {
      for ( int i = 0; i < nPointCount; ++i )
      {
        panSuccess[i] = false;
      }
      return false;
    }
    for ( int i = 0; i < nPointCount; ++i )
    {
      x[i] = ( x[i] - t->origin.x() ) / t->scaleX;
      y[i] = ( y[i] - t->origin.y() ) / ( ( t->invertYAxis ? -1 : 1 ) * t->scaleY );
      panSuccess[i] = true;
    }
  }

  return true;
}

//
// QgsHelmertGeorefTransform
//
bool QgsHelmertGeorefTransform::updateParametersFromGcps( const QVector<QgsPointXY> &sourceCoordinates, const QVector<QgsPointXY> &destinationCoordinates, bool invertYAxis )
{
  if ( sourceCoordinates.size() != destinationCoordinates.size() )
    return false;
  if ( destinationCoordinates.size() < minimumGcpCount() )
    return false;

  mHelmertParameters.invertYAxis = invertYAxis;
  try
  {
    QgsLeastSquares::helmert( sourceCoordinates, destinationCoordinates, mHelmertParameters.origin, mHelmertParameters.scale, mHelmertParameters.angle );
  }
  catch ( const std::exception & )
  {
    return false;
  }
  return true;
}

int QgsHelmertGeorefTransform::minimumGcpCount() const
{
  return 2;
}

GDALTransformerFunc QgsHelmertGeorefTransform::GDALTransformer() const
{
  return QgsHelmertGeorefTransform::helmertTransform;
}

void *QgsHelmertGeorefTransform::GDALTransformerArgs() const
{
  return ( void * ) &mHelmertParameters;
}

QgsGcpTransformerInterface::TransformMethod QgsHelmertGeorefTransform::method() const
{
  return TransformMethod::Helmert;
}

bool QgsHelmertGeorefTransform::getOriginScaleRotation( QgsPointXY &origin, double &scale, double &rotation ) const
{
  origin = mHelmertParameters.origin;
  scale = mHelmertParameters.scale;
  rotation = mHelmertParameters.angle;
  return true;
}

std::unique_ptr<QgsGcpTransformerInterface> QgsHelmertGeorefTransform::clone() const
{
  auto res = std::make_unique<QgsHelmertGeorefTransform>();
  res->mHelmertParameters = mHelmertParameters;
  return res;
}

int QgsHelmertGeorefTransform::helmertTransform( void *pTransformerArg, int bDstToSrc, int nPointCount, double *x, double *y, double *z, int *panSuccess )
{
  Q_UNUSED( z )
  const HelmertParameters *t = static_cast<const HelmertParameters *>( pTransformerArg );
  if ( !t )
    return false;

  double a = std::cos( t->angle );
  double b = std::sin( t->angle );
  const double x0 = t->origin.x();
  const double y0 = t->origin.y();
  const double s = t->scale;
  if ( !bDstToSrc )
  {
    a *= s;
    b *= s;
    for ( int i = 0; i < nPointCount; ++i )
    {
      const double xT = x[i];
      const double yT = y[i];

      if ( t->invertYAxis )
      {
        // Because rotation parameters where estimated in a CS with negative y-axis ^= down.
        // we need to apply the rotation matrix and a change of base:
        // |cos a, -sin a | |1, 0|   | cos a,  sin a|
        // |sin a,  cos a | |0,-1| = | sin a, -cos a|
        x[i] = x0 + ( a * xT + b * yT );
        y[i] = y0 + ( b * xT - a * yT );
      }
      else
      {
        x[i] = x0 + ( a * xT - b * yT );
        y[i] = y0 + ( b * xT + a * yT );
      }
      panSuccess[i] = true;
    }
  }
  else
  {
    // Guard against division by zero
    if ( std::fabs( s ) < std::numeric_limits<double>::epsilon() )
    {
      for ( int i = 0; i < nPointCount; ++i )
      {
        panSuccess[i] = false;
      }
      return false;
    }
    a /= s;
    b /= s;
    for ( int i = 0; i < nPointCount; ++i )
    {
      const double xT = x[i] - x0;
      const double yT = y[i] - y0;
      if ( t->invertYAxis )
      {
        // | cos a,  sin a |^-1   |cos a,  sin a|
        // | sin a, -cos a |    = |sin a, -cos a|
        x[i] = a * xT + b * yT;
        y[i] = b * xT - a * yT;
      }
      else
      {
        x[i] = a * xT + b * yT;
        y[i] = -b * xT + a * yT;
      }
      panSuccess[i] = true;
    }
  }
  return true;
}

//
// QgsGDALGeorefTransform
//

QgsGDALGeorefTransform::QgsGDALGeorefTransform( bool useTPS, unsigned int polynomialOrder )
  : mPolynomialOrder( std::min( 3u, polynomialOrder ) )
  , mIsTPSTransform( useTPS )
{}

QgsGDALGeorefTransform::~QgsGDALGeorefTransform()
{
  destroyGdalArgs();
}

std::unique_ptr<QgsGcpTransformerInterface> QgsGDALGeorefTransform::clone() const
{
  auto res = std::make_unique<QgsGDALGeorefTransform>( mIsTPSTransform, mPolynomialOrder );
  res->updateParametersFromGcps( mSourceCoords, mDestCoordinates, mInvertYAxis );
  return res;
}

bool QgsGDALGeorefTransform::updateParametersFromGcps( const QVector<QgsPointXY> &sourceCoordinates, const QVector<QgsPointXY> &destinationCoordinates, bool invertYAxis )
{
  mSourceCoords = sourceCoordinates;
  mDestCoordinates = destinationCoordinates;
  mInvertYAxis = invertYAxis;

  SICNU_LOG_DEBUG( SicnuLogTags::Georeferencing, QString( "GDALGeorefTransform: updating with %1 GCPs (TPS=%2, order=%3)" )
      .arg( sourceCoordinates.size() ).arg( mIsTPSTransform ).arg( mPolynomialOrder ) );

  // EN-30-F21: the length gate is authoritative and ordered FIRST — the
  // assert above it crashed Debug builds on the very input the typed
  // refusal exists for.
  if ( sourceCoordinates.size() != destinationCoordinates.size() )
    return false;
  const int n = sourceCoordinates.size();

  // EN-30-F23: RAII owns the GCP list and its id strings — the hand-rolled
  // new[]/delete[] pair leaked both when GDALCreate*Transformer threw
  // (bad_alloc inside GDAL) or when any intermediate allocation failed.
  const auto idFor = []( int i ) {
    return QStringLiteral( "gcp%1" ).arg( i ).toUtf8();
  };
  std::vector<QByteArray> gcpIds;
  gcpIds.reserve( static_cast<std::size_t>( n ) );
  std::vector<GDAL_GCP> gcpList( static_cast<std::size_t>( n ) );
  for ( int i = 0; i < n; i++ )
  {
    gcpIds.push_back( idFor( i ) );
    GDAL_GCP &gcp = gcpList[static_cast<std::size_t>( i )];
    gcp.pszId = gcpIds.back().data();
    gcp.pszInfo = nullptr;
    gcp.dfGCPPixel = sourceCoordinates[i].x();
    gcp.dfGCPLine = ( mInvertYAxis ? -1 : 1 ) * sourceCoordinates[i].y();
    gcp.dfGCPX = destinationCoordinates[i].x();
    gcp.dfGCPY = destinationCoordinates[i].y();
    gcp.dfGCPZ = 0;
  }
  destroyGdalArgs();

  GDAL_GCP *GCPList = gcpList.data();
  if ( mIsTPSTransform )
    mGDALTransformerArgs = GDALCreateTPSTransformer( n, GCPList, false );
  else
    mGDALTransformerArgs = GDALCreateGCPTransformer( n, GCPList, mPolynomialOrder, false );

  return nullptr != mGDALTransformerArgs;
}

int QgsGDALGeorefTransform::minimumGcpCount() const
{
  if ( mIsTPSTransform )
    return 1;
  else
    return ( ( mPolynomialOrder + 2 ) * ( mPolynomialOrder + 1 ) ) / 2;
}

GDALTransformerFunc QgsGDALGeorefTransform::GDALTransformer() const
{
  // Fail if no arguments were calculated through updateParametersFromGCP
  if ( !mGDALTransformerArgs )
    return nullptr;

  if ( mIsTPSTransform )
    return GDALTPSTransform;
  else
    return GDALGCPTransform;
}

void *QgsGDALGeorefTransform::GDALTransformerArgs() const
{
  return mGDALTransformerArgs;
}

QgsGcpTransformerInterface::TransformMethod QgsGDALGeorefTransform::method() const
{
  if ( mIsTPSTransform )
    return TransformMethod::ThinPlateSpline;

  switch ( mPolynomialOrder )
  {
    case 1:
      return TransformMethod::PolynomialOrder1;
    case 2:
      return TransformMethod::PolynomialOrder2;
    case 3:
      return TransformMethod::PolynomialOrder3;
  }
  return TransformMethod::InvalidTransform;
}

void QgsGDALGeorefTransform::destroyGdalArgs()
{
  if ( mGDALTransformerArgs )
  {
    if ( mIsTPSTransform )
      GDALDestroyTPSTransformer( mGDALTransformerArgs );
    else
      GDALDestroyGCPTransformer( mGDALTransformerArgs );
    mGDALTransformerArgs = nullptr;
  }
}

//
// QgsProjectiveGeorefTransform
//

QgsProjectiveGeorefTransform::QgsProjectiveGeorefTransform()
  : mParameters()
{}

std::unique_ptr<QgsGcpTransformerInterface> QgsProjectiveGeorefTransform::clone() const
{
  auto res = std::make_unique<QgsProjectiveGeorefTransform>();
  res->mParameters = mParameters;
  return res;
}

bool QgsProjectiveGeorefTransform::updateParametersFromGcps( const QVector<QgsPointXY> &sourceCoordinates, const QVector<QgsPointXY> &destinationCoordinates, bool invertYAxis )
{
  // Sibling transforms reject a length mismatch before the solver. projective()
  // only Q_ASSERTs equality, so a shorter source vector is an out-of-bounds
  // read of the normalized source points in a release build.
  if ( sourceCoordinates.size() != destinationCoordinates.size() )
    return false;
  if ( destinationCoordinates.size() < minimumGcpCount() )
    return false;

  try
  {
    if ( invertYAxis )
    {
      // HACK: flip y coordinates, because georeferencer and gdal use different conventions
      QVector<QgsPointXY> flippedPixelCoords;
      flippedPixelCoords.reserve( sourceCoordinates.size() );
      for ( const QgsPointXY &coord : sourceCoordinates )
      {
        flippedPixelCoords << QgsPointXY( coord.x(), -coord.y() );
      }

      QgsLeastSquares::projective( flippedPixelCoords, destinationCoordinates, mParameters.H );
    }
    else
    {
      QgsLeastSquares::projective( sourceCoordinates, destinationCoordinates, mParameters.H );
    }
  }
  catch ( const std::exception & )
  {
    return false;
  }

  // Invert the homography matrix using adjoint matrix
  double *H = mParameters.H;

  double adjoint[9];
  adjoint[0] = H[4] * H[8] - H[5] * H[7];
  adjoint[1] = -H[1] * H[8] + H[2] * H[7];
  adjoint[2] = H[1] * H[5] - H[2] * H[4];

  adjoint[3] = -H[3] * H[8] + H[5] * H[6];
  adjoint[4] = H[0] * H[8] - H[2] * H[6];
  adjoint[5] = -H[0] * H[5] + H[2] * H[3];

  adjoint[6] = H[3] * H[7] - H[4] * H[6];
  adjoint[7] = -H[0] * H[7] + H[1] * H[6];
  adjoint[8] = H[0] * H[4] - H[1] * H[3];

  const double det = H[0] * adjoint[0] + H[3] * adjoint[1] + H[6] * adjoint[2];

  if ( !std::isfinite( det ) || det == 0.0 )
  {
    mParameters.hasInverse = false;
  }
  else
  {
    const double oo_det = 1.0 / det;
    bool allFinite = true;
    for ( int i = 0; i < 9; i++ )
    {
      mParameters.Hinv[i] = adjoint[i] * oo_det;
      if ( !std::isfinite( mParameters.Hinv[i] ) )
      {
        allFinite = false;
      }
    }
    mParameters.hasInverse = allFinite;
  }
  return true;
}

int QgsProjectiveGeorefTransform::minimumGcpCount() const
{
  return 4;
}

GDALTransformerFunc QgsProjectiveGeorefTransform::GDALTransformer() const
{
  return QgsProjectiveGeorefTransform::projectiveTransform;
}

void *QgsProjectiveGeorefTransform::GDALTransformerArgs() const
{
  return ( void * ) &mParameters;
}

QgsGcpTransformerInterface::TransformMethod QgsProjectiveGeorefTransform::method() const
{
  return TransformMethod::Projective;
}

int QgsProjectiveGeorefTransform::projectiveTransform( void *pTransformerArg, int bDstToSrc, int nPointCount, double *x, double *y, double *z, int *panSuccess )
{
  Q_UNUSED( z )
  ProjectiveParameters *t = static_cast<ProjectiveParameters *>( pTransformerArg );
  if ( !t )
    return false;

  double *H = nullptr;
  if ( !bDstToSrc )
  {
    H = t->H;
  }
  else
  {
    if ( !t->hasInverse )
    {
      for ( int i = 0; i < nPointCount; ++i )
      {
        panSuccess[i] = false;
      }
      return false;
    }
    H = t->Hinv;
  }


  for ( int i = 0; i < nPointCount; ++i )
  {
    const double Z = x[i] * H[6] + y[i] * H[7] + H[8];
    // Projects to infinity?
    if ( std::fabs( Z ) < 1024.0 * std::numeric_limits<double>::epsilon() )
    {
      panSuccess[i] = false;
      continue;
    }
    const double X = ( x[i] * H[0] + y[i] * H[1] + H[2] ) / Z;
    const double Y = ( x[i] * H[3] + y[i] * H[4] + H[5] ) / Z;

    x[i] = X;
    y[i] = Y;

    panSuccess[i] = true;
  }

  return true;
}
