/***************************************************************************
  tests/test_mixed_swarm_w6b_18.cpp — Cluster W6b-18 regression cases.

  The dependency doctor is a diagnostic contract: it must report the discovery
  mode callers actually requested and its operating-system package guidance
  must name installable packages instead of deriving one distro from another.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "dependency doctor records explicit find_package modes [F-O-build-cmake-01-03]",
           "[buildci][w6b_18][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "cmake/SicnuDepDoctor.cmake" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( text.isEmpty() );

  CHECK( text.contains( QStringLiteral( "set(_sicnu_dep_mode \"auto\")" ) ) );
  CHECK( text.contains( QStringLiteral( "if(_sicnu_dep_a STREQUAL \"CONFIG\" OR _sicnu_dep_a STREQUAL \"MODULE\")" ) ) );
  CHECK( text.contains( QStringLiteral( "string(TOLOWER \"${_sicnu_dep_a}\" _sicnu_dep_mode)" ) ) );
  CHECK( text.count( QStringLiteral( "MODE \"${_sicnu_dep_mode}\"" ) ) == 2 );
  CHECK_FALSE( text.contains( QStringLiteral( "sicnu_dep_note(${name} FOUND_VERSION \"${_sicnu_dep_ver}\" MODE \"config\"" ) ) );
}

TEST_CASE( "dependency doctor uses explicit Fedora devel package hints [F-O-build-cmake-01-04]",
           "[buildci][w6b_18][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "cmake/SicnuDepDoctor.cmake" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( text.isEmpty() );

  CHECK( text.contains( QStringLiteral( "if(NOT _hlen EQUAL 5)" ) ) );
  CHECK( text.contains( QStringLiteral( "list(GET _h 4 _dnf)" ) ) );
  CHECK( text.contains( QStringLiteral( "set(_lines \"dnf install ${_dnf} (dnf)\")" ) ) );
  CHECK( text.contains( QStringLiteral( "libgdal-dev|gdal|gdal|gdal|gdal-devel" ) ) );
  CHECK( text.contains( QStringLiteral( "libsqlite3-dev|sqlite|sqlite|sqlite3|sqlite-devel" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "${_apt%-dev}" ) ) );
}

TEST_CASE( "dependency doctor hint map covers Python and Libtasn1 [R1-build-ci-tests-P3-05]",
           "[buildci][w6b_18][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "cmake/SicnuDepDoctor.cmake" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( text.isEmpty() );

  CHECK( text.contains( QStringLiteral( "set(_SICNU_DEP_HINT_Python" ) ) );
  CHECK( text.contains( QStringLiteral( "python3-dev|python|python3|python3|python3-devel" ) ) );
  CHECK( text.contains( QStringLiteral( "set(_SICNU_DEP_HINT_Libtasn1" ) ) );
  CHECK( text.contains( QStringLiteral( "libtasn1-6-dev|libtasn1|libtasn1|libtasn1|libtasn1-devel" ) ) );
}
