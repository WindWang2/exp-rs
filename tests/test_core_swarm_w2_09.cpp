/***************************************************************************
  tests/test_core_swarm_w2_09.cpp — Cluster W2-09 regression cases.

  Pins the locally observable repairs from this cluster:
    * a truncated LAZ header/section is rejected instead of parsing
      uninitialised stack/heap data (R1-core-P2-111/112);
    * toJsonSchema omits Hidden parameters, maps enum defaults to their
      option strings and drops non-JSON-safe defaults (R1-core-P2-119).
 ***************************************************************************/

#include "platform/portable.h"
#include <catch2/catch_test_macros.hpp>

#include "pointcloud/qgslazinfo.h"
#include "processing/qgsprocessingalgorithm.h"
#include "processing/qgsprocessingparameters.h"

#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QVariantMap>

#include <fstream>
#include <memory>

namespace
{

class SchemaTestAlgorithm : public QgsProcessingAlgorithm
{
  public:
    QString name() const override { return QStringLiteral( "schema_test" ); }
    QString displayName() const override { return QStringLiteral( "Schema Test" ); }
    QgsProcessingAlgorithm *createInstance() const override { return new SchemaTestAlgorithm(); }

    void initAlgorithm( const QVariantMap & = QVariantMap() ) override
    {
        addParameter( new QgsProcessingParameterString( QStringLiteral( "shown" ), QStringLiteral( "Shown" ), QStringLiteral( "value" ) ) );

        auto *hidden = new QgsProcessingParameterString( QStringLiteral( "secret" ), QStringLiteral( "Secret" ) );
        hidden->setFlags( Qgis::ProcessingParameterFlag::Hidden );
        addParameter( hidden );

        addParameter( new QgsProcessingParameterEnum( QStringLiteral( "mode" ), QStringLiteral( "Mode" ),
                                                      QStringList{ QStringLiteral( "alpha" ), QStringLiteral( "beta" ) }, false, 1 ) );
        addParameter( new QgsProcessingParameterNumber( QStringLiteral( "count" ), QStringLiteral( "Count" ),
                                                        Qgis::ProcessingNumberParameterType::Integer, 5 ) );
        addParameter( new QgsProcessingParameterCrs( QStringLiteral( "crs" ), QStringLiteral( "CRS" ) ) );
    }

    QVariantMap processAlgorithm( const QVariantMap &, QgsProcessingContext &, QgsProcessingFeedback * ) override
    {
        return QVariantMap();
    }
};

} // namespace

TEST_CASE( "a truncated LAZ file is rejected before parsing",
           "[core][w2_09][laz]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString path = dir.filePath( QStringLiteral( "truncated.laz" ) );

    {
        // TE-04-F02: fs::path overload uses wide file APIs on Windows.
        std::ofstream out( sicnu::portable::pathFromUtf8( path.toStdString() ), std::ios::binary );
        out.write( "LAZ", 3 );
    }

    std::ifstream file( sicnu::portable::pathFromUtf8( path.toStdString() ), std::ios::binary );
    REQUIRE( file.is_open() );

    QgsLazInfo info = QgsLazInfo::fromFile( file );
    CHECK_FALSE( info.isValid() );
    CHECK_FALSE( info.error().isEmpty() );
}

TEST_CASE( "JSON schema omits hidden parameters and maps enum defaults",
           "[core][w2_09][processing]" )
{
    SchemaTestAlgorithm algorithm;
    algorithm.initAlgorithm();

    const QVariantMap schema = algorithm.toJsonSchema();
    const QVariantMap properties = schema.value( QStringLiteral( "properties" ) ).toMap();

    CHECK_FALSE( properties.contains( QStringLiteral( "secret" ) ) );

    const QVariantMap mode = properties.value( QStringLiteral( "mode" ) ).toMap();
    CHECK( mode.value( QStringLiteral( "default" ) ).toString() == QStringLiteral( "beta" ) );

    const QVariantMap count = properties.value( QStringLiteral( "count" ) ).toMap();
    CHECK( count.value( QStringLiteral( "default" ) ).toInt() == 5 );

    // A CRS default has no JSON representation and must not be emitted raw.
    const QVariantMap crs = properties.value( QStringLiteral( "crs" ) ).toMap();
    CHECK_FALSE( crs.contains( QStringLiteral( "default" ) ) );
}
