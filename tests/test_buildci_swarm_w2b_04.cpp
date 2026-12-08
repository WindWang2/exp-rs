/***************************************************************************
  tests/test_buildci_swarm_w2b_04.cpp — Cluster W2b-04 regression case.

  The yolo-airplane detection template must carry the detection output
  contract and a fixed input size, otherwise rs:detect rejects it.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "qgsapplication.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

TEST_CASE( "yolo airplane template declares its detection contract", "[buildci][w2b_04][models]" )
{
  static int argc = 1;
  static char name[] = "test_buildci_swarm_w2b_04";
  static char *argv[] = { name, nullptr };
  static auto *application = new QgsApplication( argc, argv, false );
  (void)application;

  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "models/yolo-airplane-detection/model.json" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QJsonObject manifest = QJsonDocument::fromJson( file.readAll() ).object();
  REQUIRE_FALSE( manifest.isEmpty() );

  const QJsonObject input = manifest.value( QStringLiteral( "input" ) ).toObject();
  CHECK( input.value( QStringLiteral( "width" ) ).toInt() == 640 );
  CHECK( input.value( QStringLiteral( "height" ) ).toInt() == 640 );
  CHECK( manifest.value( QStringLiteral( "preprocess" ) ).toObject().value( QStringLiteral( "resize" ) ).toString() == QStringLiteral( "to_input" ) );

  const QJsonObject detection = manifest.value( QStringLiteral( "output" ) ).toObject().value( QStringLiteral( "detection" ) ).toObject();
  REQUIRE_FALSE( detection.isEmpty() );
  CHECK( detection.value( QStringLiteral( "layout" ) ).toString() == QStringLiteral( "xywh_objectness" ) );
  CHECK( detection.value( QStringLiteral( "conf_threshold" ) ).toDouble() > 0 );
  CHECK( detection.value( QStringLiteral( "nms_iou" ) ).toDouble() > 0 );
  CHECK( detection.value( QStringLiteral( "max_detections" ) ).toInt() > 0 );
  CHECK( detection.value( QStringLiteral( "classes" ) ).toArray().contains( QJsonValue( QStringLiteral( "airplane" ) ) ) );
}
