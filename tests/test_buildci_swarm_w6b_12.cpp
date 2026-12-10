/***************************************************************************
  tests/test_buildci_swarm_w6b_12.cpp — Cluster W6b-12 regression case.

  Supply-chain contract: no unwired legacy FetchContent download without
  URL_HASH may linger in cmake/. DownloadOtbTools.cmake fetched an OTB
  tools tarball with no checksum verification — and its URL had rotted
  (OTB-9.1.0-Linux64.tar.gz never existed upstream; the artifact is
  OTB-9.1.0-Linux.tar.gz) — so the file was deleted rather than repaired.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "unverified legacy OTB FetchContent download is removed from cmake [F-O-build-cmake-01-06]",
           "[buildci][w6b_12][cmake]" )
{
  const QString path = QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath(
      QStringLiteral( "cmake/DownloadOtbTools.cmake" ) );

  // Pre-fix the file declared FetchContent_Declare(otb_tools URL ...) with no
  // URL_HASH, so enabling it introduced an unchecked supply-chain download.
  // The reviewer-sanctioned resolution for a legacy unwired file is deletion;
  // if anyone resurrects it, this test fails until a URL_HASH pin exists.
  if ( QFile::exists( path ) )
  {
    QFile file( path );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    const QString source = QString::fromUtf8( file.readAll() );
    INFO( "DownloadOtbTools.cmake resurrected without a checksum pin" );
    CHECK( source.contains( QStringLiteral( "URL_HASH SHA256=" ) ) );
  }
  else
  {
    SUCCEED( "cmake/DownloadOtbTools.cmake deleted" );
  }
}
