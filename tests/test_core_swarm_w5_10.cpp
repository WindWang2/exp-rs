// tests/test_core_swarm_w5_10.cpp — regression anchors for the W5-10 core
// processing/proj/project issue sweep. This file is lazily registered by
// tests/CMakeLists.txt; integration and execution are owned by the coordinating lane.
#include <catch2/catch_test_macros.hpp>

#include "processing/models/qgsprocessingmodelchildparametersource.h"

#include <QFile>
#include <QString>
#include <QVariantMap>

#include <initializer_list>

namespace
{

QString repoSource( const char *relative )
{
  QFile file( QString::fromLatin1( CMAKE_SOURCE_DIR ) + QLatin1Char( '/' ) + QString::fromLatin1( relative ) );
  if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) )
    return {};
  return QString::fromUtf8( file.readAll() );
}

void requireSourceContract( const char *path, std::initializer_list<const char *> needles )
{
  const QString text = repoSource( path );
  REQUIRE_FALSE( text.isEmpty() );
  for ( const char *needle : needles )
    REQUIRE( text.contains( QString::fromLatin1( needle ) ) );
}

} // namespace

TEST_CASE( "W5-10 model child parameter source rejects out-of-range serialized enums", "[core][w5-10][processing]" )
{
  QgsProcessingModelChildParameterSource source;
  QVariantMap invalid;
  invalid.insert( QStringLiteral( "source" ), static_cast< int >( Qgis::ProcessingModelChildParameterSource::ModelOutput ) + 1 );
  CHECK_FALSE( source.loadVariant( invalid ) );
  CHECK( source.source() == Qgis::ProcessingModelChildParameterSource::StaticValue );

  QVariantMap valid;
  valid.insert( QStringLiteral( "source" ), static_cast< int >( Qgis::ProcessingModelChildParameterSource::ModelOutput ) );
  CHECK( source.loadVariant( valid ) );
  CHECK( source.source() == Qgis::ProcessingModelChildParameterSource::ModelOutput );
}

TEST_CASE( "W5-10 processing model and algorithm lifecycle contracts", "[core][w5-10][processing][source-contract]" )
{
  requireSourceContract( "src/core/processing/models/qgsprocessingmodelalgorithm.cpp",
    { "if ( outputSortKey >= 0 )", "childInputs = outerScopeChildInputs;", "contextChildResults = outerScopeContextChildResult;" } );
  requireSourceContract( "src/core/processing/models/qgsprocessingmodelchildparametersource.cpp",
    { "sourceValue > static_cast< int >( Qgis::ProcessingModelChildParameterSource::ModelOutput )", "mSource = Qgis::ProcessingModelChildParameterSource::StaticValue" } );
  requireSourceContract( "src/core/processing/qgsprocessingalgorithm.cpp",
    { "schema[ QStringLiteral( \"$schema\" ) ]", "if ( feedback )", "feedback->reportError( e.what() )" } );
  requireSourceContract( "src/core/processing/qgsprocessingalgrunnertask.cpp",
    { "mAlgorithmPrepared = mAlgorithm && mAlgorithm->prepare", "if ( mAlgorithm && mAlgorithmRun )" } );
  requireSourceContract( "src/core/processing/qgsprocessingalgrunnertask.h",
    { "bool mAlgorithmPrepared = false", "bool mAlgorithmRun = false" } );

  const QString modelSource = repoSource( "src/core/processing/models/qgsprocessingmodelalgorithm.cpp" );
  REQUIRE_FALSE( modelSource.isEmpty() );
  CHECK_FALSE( modelSource.contains( QStringLiteral( "variantToPythonLiteral( displayOutputIt.value() ) );\n            ;" ) ) );
}

TEST_CASE( "W5-10 processing parameter and registry contracts", "[core][w5-10][processing][source-contract]" )
{
  requireSourceContract( "src/core/processing/qgsprocessingparameteralignrasterlayers.cpp",
    { "if ( !layerMap.contains( u\"inputFile\"_s ) )" } );
  requireSourceContract( "src/core/processing/qgsprocessingparameterdxflayers.cpp",
    { "qobject_cast< QgsVectorLayer * >( QgsProcessingUtils::mapLayerFromString" } );
  requireSourceContract( "src/core/processing/qgsprocessingparametertypeimpl.h",
    { "QgsProcessingParameterArea::typeName()", "parameterType('sink')" } );
  requireSourceContract( "src/core/processing/qgsprocessingregistry.cpp",
    { "QMutexLocker locker( &mCachedInformationMutex )", "mCachedInformation.insert( id, info )" } );
  requireSourceContract( "src/core/processing/qgsprocessingregistry.h",
    { "mutable QMutex mCachedInformationMutex" } );
  requireSourceContract( "src/core/processing/qgsprocessingutils.cpp",
    { "if ( !field.comment().isEmpty() )", "QgsMapLayer *projectLayer = mapLayerFromStore" } );

  const QString alignSource = repoSource( "src/core/processing/qgsprocessingparameterdxflayers.cpp" );
  REQUIRE_FALSE( alignSource.isEmpty() );
  CHECK_FALSE( alignSource.contains( QStringLiteral( "static_cast<QgsVectorLayer *>( mapLayer )" ) ) );
}

TEST_CASE( "W5-10 coordinate reference system and transform contracts", "[core][w5-10][proj][source-contract]" )
{
  requireSourceContract( "src/core/proj/qgscoordinatereferencesystem.cpp",
    {
      "const QgsLocaleNumC locale",
      "allCodes.isEmpty()",
      "Operation needs translation in QgsCoordinateReferenceSystemUtils::translateProjection",
      "QgsCoordinateReferenceSystem namedCrs = crsIt.value()",
      "namedCrs.d.detach()",
      "http://www.opengis.net/def/crs/IAU/2015/%1",
      "urn:ogc:def:crs:IAU:2015:%1",
      "QDomNode childNode"
    } );
  requireSourceContract( "src/core/proj/qgscoordinatereferencesystemregistry.cpp",
    { "if ( srsResult != SQLITE_OK )", "const_cast< QgsCoordinateReferenceSystem & >( crs ).d.detach()" } );
  requireSourceContract( "src/core/proj/qgscoordinatereferencesystem_p.h",
    { "Another thread may have created the object while the lock was upgraded", "writeIt != mProjObjects.constEnd()" } );
  requireSourceContract( "src/core/proj/qgscoordinatereferencesystemutils.cpp",
    { "(C) 2022 by Nyall Dawson", "Modified Stereographic of Alaska" } );
  requireSourceContract( "src/core/proj/qgscoordinatereferencesystem_legacy_p.h",
    { "qgscoordinatereferencesystem_legacy_p.h" } );
  requireSourceContract( "src/core/proj/qgscoordinatetransform.cpp",
    { "thread_local QByteArray projPath", "horizontalCrs(%2)) failed\"_s.arg( d->mSourceCRS.authid(), d->mDestCRS.authid() )", "if ( distSourceUnits == 0 )" } );
  requireSourceContract( "src/core/proj/qgsellipsoidutils.cpp",
    { "const QList< QgsEllipsoidUtils::EllipsoidDefinition > defs = definitions()", "if ( def.acronym == ellipsoid )" } );
  requireSourceContract( "src/core/proj/qgsprojoperation.h",
    { "#endif // QGSPROJOPERATION_H" } );

  const QString crsSource = repoSource( "src/core/proj/qgscoordinatereferencesystem.cpp" );
  REQUIRE_FALSE( crsSource.isEmpty() );
  CHECK_FALSE( crsSource.contains( QStringLiteral( "qFatal( \"aborted\" )" ) ) );
  CHECK_FALSE( crsSource.contains( QStringLiteral( "setlocale( LC_ALL, \"C\" )" ) ) );

  const QString crsHeader = repoSource( "src/core/proj/qgscoordinatereferencesystem.h" );
  REQUIRE_FALSE( crsHeader.isEmpty() );
  CHECK_FALSE( crsHeader.contains( QStringLiteral( "createFromPostgisSrid" ) ) );

  const QString ellipsoidSource = repoSource( "src/core/proj/qgsellipsoidutils.cpp" );
  REQUIRE_FALSE( ellipsoidSource.isEmpty() );
  CHECK( ellipsoidSource.count( QStringLiteral( "{ \"clrk80\"," ) ) == 1 );
}

TEST_CASE( "W5-10 project model, migration, and storage contracts", "[core][w5-10][project][source-contract]" )
{
  requireSourceContract( "src/core/project/qgsmapviewsmanager.cpp",
    { "QDomElement elem3DMaps = element.firstChildElement" } );
  requireSourceContract( "src/core/project/qgsproject.cpp",
    { "if ( !layer->isValid() )\n      continue;" } );
  requireSourceContract( "src/core/project/qgsprojectdisplaysettings.cpp",
    { "project->readEntry( u\"PositionPrecision\"_s, u\"/CoordinateOrder\"_s )" } );
  requireSourceContract( "src/core/project/qgsprojectfiletransform.cpp",
    { "oldProjectProj4Nodes.count() - 1", "srsNodes.count() - 1" } );
  requireSourceContract( "src/core/project/qgsprojectstorageregistry.cpp",
    { "QgsProjectStorage *previousStorage = mBackends.value", "delete previousStorage" } );
  requireSourceContract( "src/core/project/qgsprojectstoredobjectmanagermodel.cpp",
    { "const int objectRow = mObjectManager->objects().indexOf( l )", "if ( objectRow < 0 )" } );
  requireSourceContract( "src/core/project/qgsprojectstylesettings.cpp",
    { "const int styleRow = mSettings->styles().indexOf( style )", "if ( styleRow < 0 )" } );
  requireSourceContract( "src/core/project/qgsprojectstylesettings.h",
    { "#include <memory>" } );
  requireSourceContract( "src/core/project/qgsselectivemaskingsourcesetmanagermodel.h",
    { "qgsselectivemaskingsourcesetmanagermodel.h" } );

  const QString mapViewsSource = repoSource( "src/core/project/qgsmapviewsmanager.cpp" );
  REQUIRE_FALSE( mapViewsSource.isEmpty() );
  CHECK_FALSE( mapViewsSource.contains( QStringLiteral( "QgsReadWriteContext readWriteContext" ) ) );

  const QString storageHeader = repoSource( "src/core/project/qgsprojectstylesettings.h" );
  REQUIRE_FALSE( storageHeader.isEmpty() );
  CHECK_FALSE( storageHeader.contains( QStringLiteral( "#include <memory.h>" ) ) );
}
