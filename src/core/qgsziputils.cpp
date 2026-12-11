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

#include <fstream>
#include <iostream>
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
      // #1186: bound entry count + declared uncompressed sizes (zip bombs).
      // swarm-review VD-1: these bounds are a product decision, not physics.
      // The previous 256 MiB/entry + 512 MiB/archive caps refused legitimate
      // .qgz projects that embed large attachments (raster/video/font packs):
      // QgsZipUtils::unzip is the only entry point on the .qgz open path
      // (QgsArchive::unzip <- QgsProject::unzip), so a hard refusal there
      // blocked opening a valid project outright. Each entry is buffered whole
      // while it is extracted, so the per-entry cap bounds peak RSS and the
      // total cap bounds the bytes written into the output directory; both are
      // raised far above any realistic single attachment while staying finite
      // (a declared size can still only force a bounded allocation / bounded
      // disk fill, not an unbounded one). A compression-ratio heuristic is
      // deliberately NOT used instead: sparse rasters and zero-filled masks
      // legitimately compress by well over 1000:1, so a ratio gate would
      // reject valid projects while catching nothing that these absolute caps
      // do not already bound.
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
        // bound check and the new char[len] below would consume stack garbage.
        // A corrupt central directory is exactly the input this hardening is
        // meant to reject, so fail closed instead.
        zip_stat_init( &stat );
        if ( zip_stat_index( z, i, 0, &stat ) != 0 )
        {
          QgsMessageLog::logMessage( QObject::tr( "Error reading zip entry %1: '%2'" ).arg( i ).arg( zip_strerror( z ) ) );
          zip_close( z );
          return false;
        }
        const size_t len = stat.size;
        if ( len > kMaxZipEntryBytes || totalBytes + len > kMaxZipTotalBytes )
        {
          QgsMessageLog::logMessage( QObject::tr( "Zip entry size bound exceeded (entry %1, declared %2 bytes)" ).arg( i ).arg( static_cast<qulonglong>( len ) ) );
          zip_close( z );
          return false;
        }
        totalBytes += len;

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
        const std::unique_ptr< char[] > buf( new char[len] );
        // zip_fread returns the number of bytes read; a short read leaves the
        // rest of the buffer uninitialised. Treat anything but the declared
        // length as a corrupt entry instead of writing heap garbage.
        const zip_int64_t bytesRead = zip_fread( file, buf.get(), len );
        if ( bytesRead != static_cast<zip_int64_t>( len ) )
        {
          zip_fclose( file );
          QgsMessageLog::logMessage( QObject::tr( "Error reading file: '%1' (expected %2 bytes, got %3)" )
                                     .arg( zip_strerror( z ) )
                                     .arg( static_cast<qulonglong>( len ) )
                                     .arg( bytesRead ) );
          return false;
        }

        const QString fileName( stat.name );
        if ( fileName.endsWith( "/" ) )
        {
          // Directory entry: no content written, but its handle must close.
          zip_fclose( file );
          continue;
        }

        const QFileInfo newFile( QDir( dir ), fileName );

        if ( !QString( QDir::cleanPath( newFile.absolutePath() ) + u"/"_s ).startsWith( QDir( dir ).absolutePath() + u"/"_s ) )
        {
          QgsMessageLog::logMessage( QObject::tr( "Skipped file %1 outside of the directory %2" ).arg( newFile.absoluteFilePath(), QDir( dir ).absolutePath() ) );
          zip_fclose( file );
          continue;
        }

        // Create path for a new file if it does not exist.
        if ( !newFile.absoluteDir().exists() )
        {
          if ( !QDir( dir ).mkpath( newFile.absolutePath() ) )
            QgsMessageLog::logMessage( QObject::tr( "Failed to create a subdirectory %1/%2" ).arg( dir ).arg( fileName ) );
        }

        QFile outFile( newFile.absoluteFilePath() );
        if ( !outFile.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
        {
          QgsMessageLog::logMessage( QObject::tr( "Could not write to %1" ).arg( newFile.absoluteFilePath() ) );
        }
        else
        {
          outFile.write( buf.get(), len );
        }
        zip_fclose( file );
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
  if ( zip.isEmpty() && !QFileInfo::exists( zip ) )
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
        // zip_stat_index does not initialise the struct on failure; reading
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

  // #1872: st.size above INT_MAX casts negative; do not read if resize did not grow the buffer.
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
