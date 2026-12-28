/***************************************************************************
                            qgsziputils.cpp
                          ---------------------
    begin                : Jul 2017
    copyright            : (C) 2017 by Paul Blottiere
    email                : paul.blottiere@oslandia.com
 ***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "qgsziputils.h"

// ANTIGRAVITY: bounded streaming extraction uses a fixed-size chunk buffer.
#include <array>
#include <fstream>
#include <iostream>
// ANTIGRAVITY: zip-entry size hardening uses explicit numeric limits.
#include <limits>
#include <zip.h>
#include <zlib.h>

#include "qgslogger.h"
#include "qgsmessagelog.h"

#include <QDir>
#include <QFileInfo>
#include <QString>

using namespace Qt::StringLiterals;

bool QgsZipUtils::isZipFile( const QString &filename )
{
  return QFileInfo( filename ).suffix().compare( "qgz"_L1, Qt::CaseInsensitive ) == 0;
}

bool QgsZipUtils::unzip( const QString &zipFilename, const QString &dir, QStringList &files, bool checkConsistency )
{
  files.clear();

  if ( !QFileInfo::exists( zipFilename ) )
  {
    QgsMessageLog::logMessage( QObject::tr( "Error zip file does not exist: '%1'" ).arg( zipFilename ) );
    return false;
  }
  else if ( zipFilename.isEmpty() )
  {
    QgsMessageLog::logMessage( QObject::tr( "Error zip filename is empty" ) );
    return false;
  }
  else if ( !QDir( dir ).exists( dir ) )
  {
    QgsMessageLog::logMessage( QObject::tr( "Error output dir does not exist: '%1'" ).arg( dir ) );
    return false;
  }
  else if ( !QFileInfo( dir ).isDir() )
  {
    QgsMessageLog::logMessage( QObject::tr( "Error output dir is not a directory: '%1'" ).arg( dir ) );
    return false;
  }
  else if ( !QFileInfo( dir ).isWritable() )
  {
    QgsMessageLog::logMessage( QObject::tr( "Error output dir is not writable: '%1'" ).arg( dir ) );
    return false;
  }

  int rc = 0;
  const QByteArray fileNamePtr = zipFilename.toUtf8();
  struct zip *z = zip_open( fileNamePtr.constData(), checkConsistency ? ZIP_CHECKCONS : 0, &rc );

  if ( rc == ZIP_ER_OK && z )
  {
    const int count = zip_get_num_entries( z, ZIP_FL_UNCHANGED );
    if ( count != -1 )
    {
      // ANTIGRAVITY: bound entry count + declared uncompressed sizes (zip bombs).
      // swarm-review VD-1: these bounds are a product decision, not physics.
      // The previous 256 MiB/entry + 512 MiB/archive caps refused legitimate
      // .qgz projects that embed large attachments (raster/video/font packs):
      // QgsZipUtils::unzip is the only entry point on the .qgz open path
      // (QgsArchive::unzip <- QgsProject::unzip), so a hard refusal there
      // blocked opening a valid project outright. Entries are streamed in
      // bounded chunks, so the per-entry cap bounds bytes written for one
      // attachment and the total cap bounds the bytes written into the output
      // directory; both are raised far above realistic single attachments
      // while staying finite. A compression-ratio heuristic is deliberately
      // NOT used instead: sparse rasters and zero-filled masks legitimately
      // compress by well over 1000:1, so a ratio gate would reject valid
      // projects while catching nothing that these absolute caps do not
      // already bound.
      constexpr int kMaxZipEntries = 65536;
      constexpr zip_uint64_t kMaxZipEntryBytes = 8ull * 1024ull * 1024ull * 1024ull;
      constexpr zip_uint64_t kMaxZipTotalBytes = 32ull * 1024ull * 1024ull * 1024ull;
      if ( count > kMaxZipEntries )
      {
        QgsMessageLog::logMessage( QObject::tr( "Zip has %1 entries; refusing above %2" ).arg( count ).arg( kMaxZipEntries ) );
        zip_close( z );
        return false;
      }
      struct zip_stat stat;
      // swarm-review VD-1: accumulate in 64 bits so the raised total cap is
      // actually enforced (a size_t sum wraps on 32-bit builds).
      zip_uint64_t totalBytes = 0;

      for ( int i = 0; i < count; i++ )
      {
        // swarm-review VD-2: zip_stat_index() does NOT zip_stat_init() the
        // caller's struct — on failure it leaves it untouched, so the size
        // bound check and extraction below would consume stack garbage.
        // A corrupt central directory is exactly the input this hardening is
        // meant to reject, so fail closed instead.
        zip_stat_init( &stat );
        if ( zip_stat_index( z, i, 0, &stat ) != 0 )
        {
          QgsMessageLog::logMessage( QObject::tr( "Error reading zip entry %1: '%2'" ).arg( i ).arg( zip_strerror( z ) ) );
          zip_close( z );
          return false;
        }
        // ANTIGRAVITY: enforce the declared-size caps in zip_uint64_t before
        // any narrowing, then stream the payload in bounded chunks so a large
        // entry cannot force a same-sized heap allocation.
        if ( stat.size > kMaxZipEntryBytes || stat.size > kMaxZipTotalBytes - totalBytes )
        {
          QgsMessageLog::logMessage( QObject::tr( "Zip entry size bound exceeded (entry %1, declared %2 bytes)" ).arg( i ).arg( static_cast<qulonglong>( stat.size ) ) );
          zip_close( z );
          return false;
        }
        totalBytes += stat.size;

        if ( !stat.name )
        {
          QgsMessageLog::logMessage( QObject::tr( "Error reading zip entry %1: missing name" ).arg( i ) );
          zip_close( z );
          return false;
        }

        const QString fileName( stat.name );
        if ( fileName.endsWith( "/" ) )
          continue;

        const QFileInfo newFile( QDir( dir ), fileName );

        if ( !QString( QDir::cleanPath( newFile.absolutePath() ) + u"/"_s ).startsWith( QDir( dir ).absolutePath() + u"/"_s ) )
        {
          QgsMessageLog::logMessage( QObject::tr( "Skipped file %1 outside of the directory %2" ).arg( newFile.absoluteFilePath(), QDir( dir ).absolutePath() ) );
          continue;
        }

        // Create path for a new file if it does not exist.
        if ( !newFile.absoluteDir().exists() )
        {
          if ( !QDir( dir ).mkpath( newFile.absolutePath() ) )
            QgsMessageLog::logMessage( QObject::tr( "Failed to create a subdirectory %1/%2" ).arg( dir ).arg( fileName ) );
        }

        // swarm-review VD-2: an archive can pass zip_open() and still fail to
        // open an individual entry (e.g. its local header offset is garbage);
        // zip_fread() on that null handle would be undefined behaviour.
        struct zip_file *file = zip_fopen_index( z, i, 0 );
        if ( !file )
        {
          QgsMessageLog::logMessage( QObject::tr( "Error opening zip entry %1: '%2'" ).arg( i ).arg( zip_strerror( z ) ) );
          zip_close( z );
          return false;
        }

        QFile outFile( newFile.absoluteFilePath() );
        if ( !outFile.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
        {
          QgsMessageLog::logMessage( QObject::tr( "Could not write to %1" ).arg( newFile.absoluteFilePath() ) );
          zip_fclose( file );
          zip_close( z );
          return false;
        }

        std::array<char, 64 * 1024> buffer;
        zip_uint64_t remaining = stat.size;
        bool copyOk = true;
        while ( remaining > 0 )
        {
          const zip_uint64_t bytesToRead = remaining < buffer.size() ? remaining : buffer.size();
          const zip_int64_t bytesRead = zip_fread( file, buffer.data(), bytesToRead );
          if ( bytesRead <= 0 || static_cast<zip_uint64_t>( bytesRead ) > bytesToRead )
          {
            copyOk = false;
            break;
          }

          const qint64 bytesToWrite = static_cast<qint64>( bytesRead );
          if ( outFile.write( buffer.data(), bytesToWrite ) != bytesToWrite )
          {
            copyOk = false;
            break;
          }
          remaining -= static_cast<zip_uint64_t>( bytesRead );
        }

        const int closeResult = zip_fclose( file );
        if ( !copyOk || closeResult != 0 )
        {
          outFile.close();
          QFile::remove( newFile.absoluteFilePath() );
          QgsMessageLog::logMessage( QObject::tr( "Error extracting file '%1' from zip archive '%2'" ).arg( fileName, zipFilename ) );
          zip_close( z );
          return false;
        }

        files.append( newFile.absoluteFilePath() );
      }
    }
    else
    {
      zip_close( z );
      QgsMessageLog::logMessage( QObject::tr( "Error getting files: '%1'" ).arg( zip_strerror( z ) ) );
      return false;
    }

    zip_close( z );
  }
  else
  {
    QgsMessageLog::logMessage( QObject::tr( "Error opening zip archive: '%1' (Error code: %2)" ).arg( z ? zip_strerror( z ) : zipFilename ).arg( rc ) );
    return false;
  }

  return true;
}

bool QgsZipUtils::zip( const QString &zipFilename, const QStringList &files, bool overwrite )
{
  if ( zipFilename.isEmpty() )
  {
    QgsMessageLog::logMessage( QObject::tr( "Error zip filename is empty" ) );
    return false;
  }

  int rc = 0;
  const QByteArray zipFileNamePtr = zipFilename.toUtf8();
  struct zip *z = zip_open( zipFileNamePtr.constData(), overwrite ? ( ZIP_CREATE | ZIP_TRUNCATE ) : ZIP_CREATE, &rc );

  if ( rc == ZIP_ER_OK && z )
  {
    for ( const auto &file : files )
    {
      const QFileInfo fileInfo( file );
      if ( !fileInfo.exists() )
      {
        QgsMessageLog::logMessage( QObject::tr( "Error input file does not exist: '%1'" ).arg( file ) );
        zip_close( z );
        return false;
      }

      const QByteArray fileNamePtr = file.toUtf8();
      zip_source *src = zip_source_file( z, fileNamePtr.constData(), 0, 0 );
      if ( src )
      {
        const QByteArray fileInfoPtr = fileInfo.fileName().toUtf8();
#if LIBZIP_VERSION_MAJOR < 1
        rc = ( int ) zip_add( z, fileInfoPtr.constData(), src );
#else
        rc = ( int ) zip_file_add( z, fileInfoPtr.constData(), src, 0 );
#endif
        if ( rc == -1 )
        {
          QgsMessageLog::logMessage( QObject::tr( "Error adding file '%1': %2" ).arg( file, zip_strerror( z ) ) );
          zip_source_free( src );
          zip_close( z );
          return false;
        }
      }
      else
      {
        QgsMessageLog::logMessage( QObject::tr( "Error creating data source '%1': %2" ).arg( file, zip_strerror( z ) ) );
        zip_close( z );
        return false;
      }
    }

    zip_close( z );
  }
  else
  {
    QgsMessageLog::logMessage( QObject::tr( "Error creating zip archive '%1': %2" ).arg( zipFilename, z ? zip_strerror( z ) : zipFilename ) );
    return false;
  }

  return true;
}

bool QgsZipUtils::decodeGzip( const QByteArray &bytesIn, QByteArray &bytesOut )
{
  return decodeGzip( bytesIn.constData(), bytesIn.count(), bytesOut );
}

bool QgsZipUtils::decodeGzip( const char *bytesIn, std::size_t size, QByteArray &bytesOut )
{
  unsigned char *bytesInPtr = reinterpret_cast<unsigned char *>( const_cast<char *>( bytesIn ) );
  uint bytesInLeft = static_cast<uint>( size );

  const uint CHUNK = 16384;
  unsigned char out[CHUNK];
  const int DEC_MAGIC_NUM_FOR_GZIP = 16;

  // allocate inflate state
  z_stream strm;
  strm.zalloc = Z_NULL;
  strm.zfree = Z_NULL;
  strm.opaque = Z_NULL;
  strm.avail_in = 0;
  strm.next_in = Z_NULL;

  int ret = inflateInit2( &strm, MAX_WBITS + DEC_MAGIC_NUM_FOR_GZIP );
  if ( ret != Z_OK )
  {
    inflateEnd( &strm );
    return false;
  }

  while ( ret != Z_STREAM_END ) // done when inflate() says it's done
  {
    // prepare next chunk
    const uint bytesToProcess = std::min( CHUNK, bytesInLeft );
    strm.next_in = bytesInPtr;
    strm.avail_in = bytesToProcess;
    bytesInPtr += bytesToProcess;
    bytesInLeft -= bytesToProcess;

    if ( bytesToProcess == 0 )
      break; // we end with an error - no more data but inflate() wants more data

    // run inflate() on input until output buffer not full
    do
    {
      strm.avail_out = CHUNK;
      strm.next_out = out;
      ret = inflate( &strm, Z_NO_FLUSH );
      Q_ASSERT( ret != Z_STREAM_ERROR ); // state not clobbered
      if ( ret == Z_NEED_DICT || ret == Z_DATA_ERROR || ret == Z_MEM_ERROR )
      {
        inflateEnd( &strm );
        return false;
      }
      const unsigned have = CHUNK - strm.avail_out;
      bytesOut.append( QByteArray::fromRawData( reinterpret_cast<const char *>( out ), static_cast<int>( have ) ) );
    } while ( strm.avail_out == 0 );
  }

  inflateEnd( &strm );
  return ret == Z_STREAM_END;
}

bool QgsZipUtils::encodeGzip( const QByteArray &bytesIn, QByteArray &bytesOut )
{
  unsigned char *bytesInPtr = reinterpret_cast<unsigned char *>( const_cast<char *>( bytesIn.constData() ) );
  const uint bytesInLeft = static_cast<uint>( bytesIn.count() );

  const uint CHUNK = 16384;
  unsigned char out[CHUNK];
  const int DEC_MAGIC_NUM_FOR_GZIP = 16;

  // allocate deflate state
  z_stream strm;
  strm.zalloc = Z_NULL;
  strm.zfree = Z_NULL;
  strm.opaque = Z_NULL;

  int ret = deflateInit2( &strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, MAX_WBITS + DEC_MAGIC_NUM_FOR_GZIP, 8, Z_DEFAULT_STRATEGY );
  if ( ret != Z_OK )
    return false;

  strm.avail_in = bytesInLeft;
  strm.next_in = bytesInPtr;

  // run deflate() on input until output buffer not full, finish
  // compression if all of source has been read in
  do
  {
    strm.avail_out = CHUNK;
    strm.next_out = out;
    ret = deflate( &strm, Z_FINISH );  // no bad return value
    Q_ASSERT( ret != Z_STREAM_ERROR ); // state not clobbered

    const unsigned have = CHUNK - strm.avail_out;
    bytesOut.append( QByteArray::fromRawData( reinterpret_cast<const char *>( out ), static_cast<int>( have ) ) );
  } while ( strm.avail_out == 0 );
  Q_ASSERT( ret == Z_STREAM_END ); // stream will be complete

  // clean up and return
  deflateEnd( &strm );
  return true;
}

const QStringList QgsZipUtils::files( const QString &zip )
{
  if ( zip.isEmpty() || !QFileInfo::exists( zip ) )
  {
    return QStringList();
  }
  QStringList files;

  int rc = 0;
  const QByteArray fileNamePtr = zip.toUtf8();
  struct zip *z = zip_open( fileNamePtr.constData(), 0, &rc );

  if ( rc == ZIP_ER_OK && z )
  {
    const int count = zip_get_num_entries( z, ZIP_FL_UNCHANGED );
    if ( count != -1 )
    {
      struct zip_stat stat;

      for ( int i = 0; i < count; i++ )
      {
        // ANTIGRAVITY: zip_stat_index does not initialise the struct on failure; reading
        // stat.name afterwards would read stack garbage.
        zip_stat_init( &stat );
        if ( zip_stat_index( z, i, 0, &stat ) != 0 || !stat.name )
        {
          QgsMessageLog::logMessage( QObject::tr( "Error reading zip entry %1: '%2'" ).arg( i ).arg( zip_strerror( z ) ) );
          continue;
        }
        files << QString( stat.name );
      }
    }

    zip_close( z );
  }

  return files;
}

bool QgsZipUtils::extractFileFromZip( const QString &zipFilename, const QString &filenameInZip, QByteArray &bytesOut )
{
  if ( !QFileInfo::exists( zipFilename ) )
  {
    QgsMessageLog::logMessage( QObject::tr( "Error zip file does not exist: '%1'" ).arg( zipFilename ) );
    return false;
  }

  if ( filenameInZip.isEmpty() )
  {
    QgsMessageLog::logMessage( QObject::tr( "Error file name in zip is empty" ) );
    return false;
  }

  int err = 0;
  const QByteArray zipFilenamePtr = zipFilename.toUtf8();
  struct zip *z = zip_open( zipFilenamePtr.constData(), 0, &err );
  if ( !z )
  {
    zip_error_t error;
    zip_error_init_with_code( &error, err );
    QgsMessageLog::logMessage( QObject::tr( "Error opening zip archive '%1': %2" ).arg( zipFilename, zip_error_strerror( &error ) ) );
    zip_error_fini( &error );
    return false;
  }

  const QByteArray filenameInZipPtr = filenameInZip.toUtf8();
  struct zip_stat st;
  zip_stat_init( &st );
  if ( zip_stat( z, filenameInZipPtr.constData(), 0, &st ) != 0 )
  {
    QgsMessageLog::logMessage( QObject::tr( "File '%1' not found in zip archive '%2': %3" ).arg( filenameInZip, zipFilename, zip_strerror( z ) ) );
    zip_close( z );
    return false;
  }

  zip_file *zf = zip_fopen( z, filenameInZipPtr.constData(), 0 );
  if ( !zf )
  {
    QgsMessageLog::logMessage( QObject::tr( "Could not open file '%1' in zip archive '%2': %3" ).arg( filenameInZip, zipFilename, zip_strerror( z ) ) );
    zip_close( z );
    return false;
  }

  // ANTIGRAVITY: #1872 hardening — reject oversized declared entry sizes
  // before narrowing them to int or resizing the output buffer.
  // extractFileFromZip() buffers the whole entry in memory before any byte is
  // read, so a high-compression-ratio archive (e.g. a crafted .slpk metadata
  // entry) would otherwise make the caller allocate up to INT_MAX bytes on a
  // single stat. Callers (QgsEsriI3SDataProvider) fetch slpk metadata JSON and
  // tile content, whose realistic sizes stay far below this bound; 512 MiB
  // keeps multi-hundred-MB tiles working while capping zip-bomb allocations.
  constexpr zip_uint64_t kMaxExtractFileBytes = 512ull * 1024ull * 1024ull;
  if ( st.size > kMaxExtractFileBytes )
  {
    QgsMessageLog::logMessage( QObject::tr( "File '%1' in zip archive '%2' declares an invalid size (%3 bytes)." ).arg( filenameInZip, zipFilename ).arg( static_cast<qulonglong>( st.size ) ) );
    zip_fclose( zf );
    zip_close( z );
    return false;
  }

  if ( st.size > static_cast<zip_uint64_t>( std::numeric_limits<int>::max() ) )
  {
    QgsMessageLog::logMessage( QObject::tr( "File '%1' in zip archive '%2' declares an invalid size (%3 bytes)." ).arg( filenameInZip, zipFilename ).arg( static_cast<qulonglong>( st.size ) ) );
    zip_fclose( zf );
    zip_close( z );
    return false;
  }

  const int declaredSize = static_cast<int>( st.size );
  if ( declaredSize < 0 )
  {
    QgsMessageLog::logMessage( QObject::tr( "File '%1' in zip archive '%2' declares an invalid size (%3 bytes)." ).arg( filenameInZip, zipFilename ).arg( static_cast<qulonglong>( st.size ) ) );
    zip_fclose( zf );
    zip_close( z );
    return false;
  }

  bytesOut.resize( declaredSize );
  if ( bytesOut.size() != declaredSize )
  {
    QgsMessageLog::logMessage( QObject::tr( "Could not allocate buffer for file '%1' in zip archive '%2'." ).arg( filenameInZip, zipFilename ) );
    zip_fclose( zf );
    zip_close( z );
    return false;
  }

  const zip_int64_t readBytes = zip_fread( zf, bytesOut.data(), static_cast<zip_uint64_t>( bytesOut.size() ) );

  zip_fclose( zf );
  zip_close( z );

  // If successful, the number of bytes actually read is returned.
  if ( static_cast<zip_uint64_t>( readBytes ) != st.size )
  {
    QgsMessageLog::logMessage( QObject::tr( "Error reading file '%1' from zip archive '%2'." ).arg( filenameInZip, zipFilename ) );
    return false;
  }

  return true;
}
