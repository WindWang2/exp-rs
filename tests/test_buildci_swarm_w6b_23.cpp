/***************************************************************************
  tests/test_buildci_swarm_w6b_23.cpp — Cluster W6b-23 regression case.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "vendored dependency prefixes are deduplicated before prepending [F-O-build-cmake-01-05]",
           "[buildci][w6b_23][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "cmake/vendor_deps.cmake" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( text.isEmpty() );

  CHECK( text.contains( QStringLiteral( "list(REMOVE_ITEM _sicnu_vendor_cmake_prefix \"${SICNU_VENDOR_PREFIX}\")" ) ) );
  CHECK( text.contains( QStringLiteral( "list(PREPEND _sicnu_vendor_cmake_prefix \"${SICNU_VENDOR_PREFIX}\")" ) ) );
  CHECK( text.contains( QStringLiteral( "list(REMOVE_ITEM _sicnu_vendor_find_root \"${SICNU_VENDOR_PREFIX}\")" ) ) );
  CHECK( text.contains( QStringLiteral( "list(PREPEND _sicnu_vendor_find_root \"${SICNU_VENDOR_PREFIX}\")" ) ) );
  CHECK( text.contains( QStringLiteral( "list(FIND _sicnu_vendor_pkg_config_entries \"${_sicnu_vendor_pkg_config_dir}\" _sicnu_vendor_pkg_config_index)" ) ) );
  CHECK( text.contains( QStringLiteral( "if(_sicnu_vendor_pkg_config_index EQUAL -1)" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "set(CMAKE_PREFIX_PATH \"${SICNU_VENDOR_PREFIX};${CMAKE_PREFIX_PATH}\"" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "set(CMAKE_FIND_ROOT_PATH \"${SICNU_VENDOR_PREFIX};${CMAKE_FIND_ROOT_PATH}\"" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "set(ENV{PKG_CONFIG_PATH} \"${SICNU_VENDOR_PREFIX}/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}\")" ) ) );
}
