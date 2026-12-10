/***************************************************************************
  tests/test_buildcitests_swarm_w6b_15.cpp — Cluster W6b-15 regression case.

  The version guard must test the CMake variable's truth value. EXISTS is a
  filesystem predicate and a literal variable name is not the variable value.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "QScintilla version guard tests variable emptiness [R1-build-ci-tests-P3-07]",
           "[buildci][w6b_15][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "cmake/FindQScintilla.cmake" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( text.isEmpty() );

  CHECK( text.contains( QStringLiteral( "IF(QSCINTILLA_INCLUDE_DIR AND NOT QSCINTILLA_VERSION_STR)" ) ) );
  CHECK( text.contains( QStringLiteral( "ENDIF(QSCINTILLA_INCLUDE_DIR AND NOT QSCINTILLA_VERSION_STR)" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "NOT EXISTS QSCINTILLA_VERSION_STR" ) ) );
}
