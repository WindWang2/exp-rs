#include "gdal_raster_source_provider.h"

#include <algorithm>
#include <array>
#include <cstring>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QThread>
#include <QUrl>
#include <QString>
#include <QStringList>

#include <cpl_conv.h>
#include <gdal.h>

#include "data/band_role.h"
#include "data/offline_mode.h"
#include "data/providers/remote_source_cache.h"
#include "gdal_runtime.h"
#include "geospatial/remote/offline_gate.h"
#include "geospatial/remote/process_network_policy.h"
#include "geospatial/remote/range_cache.h"
#include "geospatial/remote/safe_remote_open.h"

namespace sicnu::data::providers
{

namespace
{

/// Raster file extensions GDAL handles locally. `.hdr` is admitted because it is
/// the ENVI sidecar users select; the data file is resolved below.
const QStringList &rasterExtensions()
{
  static const QStringList extensions{
    QStringLiteral( "tif" ),  QStringLiteral( "tiff" ), QStringLiteral( "img" ),
    QStringLiteral( "vrt" ),  QStringLiteral( "jp2" ),  QStringLiteral( "png" ),
    QStringLiteral( "jpg" ),  QStringLiteral( "jpeg" ), QStringLiteral( "asc" ),
    QStringLiteral( "dat" ),  QStringLiteral( "hdr" ),  QStringLiteral( "bil" ),
    QStringLiteral( "bsq" ),  QStringLiteral( "bip" ),  QStringLiteral( "raw" ),
    QStringLiteral( "nc" ),   QStringLiteral( "hdf" ),  QStringLiteral( "h5" ),
    QStringLiteral( "kea" ),
  };
  return extensions;
}

/// True when `path` (typically extensionless) has an ENVI `.hdr`/`.HDR` sibling.
/// Matches the GF_1 + GF_1.HDR layout that users open without an extension.
bool hasEnviHeaderSibling( const QString &path )
{
  const QFileInfo info( path );
  const QString absolute = info.absoluteFilePath();
  return QFile::exists( absolute + QStringLiteral( ".hdr" ) ) ||
         QFile::exists( absolute + QStringLiteral( ".HDR" ) );
}

/// Resolve the ENVI binary data file for a `.hdr` selection. A `.hdr` is only a
/// sidecar; GDAL opens the paired binary. Returns the original path unchanged
/// when no sibling data file exists (GDAL will then report the open error).
QString resolveEnviDataPath( const QString &path )
{
  const QFileInfo info( path );
  if ( info.suffix().toLower() != QStringLiteral( "hdr" ) )
    return path;

  const QString dir = info.absolutePath();
  const QString base = info.completeBaseName(); // strips the .hdr suffix
  const QStringList candidates{
    QDir( dir ).filePath( base ),
    QDir( dir ).filePath( base + QStringLiteral( ".dat" ) ),
    QDir( dir ).filePath( base + QStringLiteral( ".img" ) ),
    QDir( dir ).filePath( base + QStringLiteral( ".bil" ) ),
    QDir( dir ).filePath( base + QStringLiteral( ".bsq" ) ),
    QDir( dir ).filePath( base + QStringLiteral( ".bip" ) ),
    QDir( dir ).filePath( base + QStringLiteral( ".raw" ) ),
  };
  for ( const QString &candidate : candidates )
  {
    const QFileInfo candidateInfo( candidate );
    if ( candidateInfo.exists() && candidateInfo.isFile() )
      return candidateInfo.absoluteFilePath();
  }
  return path;
}

/// True for network-hosted raster sources that GDAL opens through its /vsi*
/// virtual-file layer or an http(s) URL directly. Remote identity must never
/// touch QFileInfo: on Windows a "/vsicurl/..." string is not absolute and
/// absoluteFilePath() would silently prepend a drive letter, corrupting the
/// source (the local-existence probe then misclassified it as Missing).
bool isRemoteRasterSource( const QString &path )
{
  if ( path.isEmpty() )
    return false;
  if ( path.startsWith( QStringLiteral( "/vsi" ), Qt::CaseInsensitive ) )
    return true; // /vsicurl/, /vsis3/, /vsigs/, /vsiaz/, /vsihdfs/ ...
  return path.startsWith( QStringLiteral( "http://" ), Qt::CaseInsensitive ) ||
         path.startsWith( QStringLiteral( "https://" ), Qt::CaseInsensitive );
}

/// File-extension of a raster source, ignoring VSI wrappers, query strings,
/// and URL fragments. `scene.tif?X-Amz-Signature=…` therefore yields `tif`.
QString rasterSuffix( const QString &source )
{
  QString path = source.trimmed();
  if ( path.isEmpty() )
    return {};

  while ( path.startsWith( QLatin1String( "/vsi" ), Qt::CaseInsensitive ) )
  {
    const int slash = path.indexOf( QLatin1Char( '/' ), 1 );
    if ( slash < 0 )
      break;
    path = path.mid( slash + 1 );
  }

  if ( path.startsWith( QLatin1String( "http://" ), Qt::CaseInsensitive ) ||
       path.startsWith( QLatin1String( "https://" ), Qt::CaseInsensitive ) )
  {
    path = QUrl( path ).path();
  }
  else
  {
    const int query = path.indexOf( QLatin1Char( '?' ) );
    if ( query >= 0 )
      path = path.left( query );
    const int fragment = path.indexOf( QLatin1Char( '#' ) );
    if ( fragment >= 0 )
      path = path.left( fragment );
  }
  return QFileInfo( path ).suffix().toLower();
}

/// Canonical identity of a subdataset spelling: the CONTAINER's canonical
/// (symlink-followed) path inside the unchanged spelling shape, so relative
/// and absolute spellings of one member collapse onto one SourceKey. A
/// missing container anchors on its canonical PARENT directory (the same
/// rule plain paths use — risk A1): alternate spellings of a not-yet-
/// existing member share one SourceKey with the canonical spelling it will
/// get once the container appears, so it can never be registered twice.
QString canonicalSubdatasetSpelling( const SubdatasetSpelling &spelling,
                                     const QString &rawPath )
{
  const QFileInfo info( spelling.container );
  const QString canonical = info.canonicalFilePath();
  const int colon = rawPath.indexOf( QLatin1Char( ':' ) );
  QString container = canonical;
  if ( container.isEmpty() )
  {
    const QString parentCanonical = info.dir().canonicalPath();
    container = parentCanonical.isEmpty()
                  ? info.absoluteFilePath() // whole tree missing (R2 N3):
                                            // still collapse spellings
                  : parentCanonical + QLatin1Char( '/' ) + info.fileName();
  }
  return rawPath.left( colon + 1 ) + QLatin1Char( '"' ) + container
         + QLatin1Char( '"' ) + QLatin1Char( ':' ) + spelling.member;
}

/// Network-backed rasters (HTTP and cloud VSI). Local /vsimem/ and /vsizip/
/// of files are remote-identity sources but must still GDALOpen locally.
/// Container handlers (/vsizip/, /vsitar/, /vsigzip/, /vsirangecache/) are
/// unwrapped first: GDAL resolves their inner path with the same VSI rules,
/// so `/vsizip//vsicurl/https://…` is a network open even though its
/// outermost prefix is local — the app-thread deferral and the offline gate
/// must see it as one.
bool isNetworkRasterSource( const QString &path )
{
  static const char *const kNetworkVsi[] = {
    "/vsicurl/", "/vsicurl_streaming/", "/vsis3/", "/vsigs/", "/vsiaz/",
    "/vsiadls/", "/vsihdfs/", "/vsioss/", "/vsiswift/",
  };
  static const char *const kWrapperVsi[] = {
    "/vsizip/", "/vsitar/", "/vsigzip/", "/vsirangecache/",
  };
  QString current = path;
  // Bounded unwrap: nested containers are legal, a cyclic spelling is not.
  for ( int depth = 0; depth < 8; ++depth )
  {
    if ( current.startsWith( QLatin1String( "http://" ), Qt::CaseInsensitive ) ||
         current.startsWith( QLatin1String( "https://" ), Qt::CaseInsensitive ) )
      return true;
    for ( const char *prefix : kNetworkVsi )
    {
      if ( current.startsWith( QLatin1String( prefix ), Qt::CaseInsensitive ) )
        return true;
    }
    bool unwrapped = false;
    for ( const char *prefix : kWrapperVsi )
    {
      if ( current.startsWith( QLatin1String( prefix ), Qt::CaseInsensitive ) )
      {
        current = current.mid( static_cast<int>( std::strlen( prefix ) ) );
        unwrapped = true;
        break;
      }
    }
    if ( !unwrapped )
      return false;
  }
  return false;
}

/// Catalog resolve must not GDALOpen a network source on the application
/// thread (project restore, DataManager mutations). No QCoreApplication
/// means there is no worker to marshal onto — still skip the hang.
bool shouldDeferNetworkRasterOpen()
{
  const QCoreApplication *app = QCoreApplication::instance();
  if ( !app )
    return true;
  return QThread::currentThread() == app->thread();
}

/// One-time process defaults for remote reads: bounded timeouts/retries so a
/// dead host fails in seconds, never overriding an explicit user setting.
/// Single source of truth (Reliability 4.0): the shared HTTP retry/timeout/
/// cache keys live in configureRemoteCachingDefaults(); this wrapper only
/// adds the provider-specific HTTP/2 preference on top.
void configureRemoteHttpDefaults()
{
  configureRemoteCachingDefaults();
  static const struct { const char *key; const char *value; } kProviderDefaults[] = {
    { "GDAL_HTTP_VERSION", "2" },
  };
  for ( const auto &d : kProviderDefaults )
  {
    if ( !CPLGetConfigOption( d.key, nullptr ) )
      CPLSetConfigOption( d.key, d.value );
  }
}

/// Canonicalize a source path: follow symlinks, collapse `.`/`..`, and rewrite
/// an ENVI `.hdr` selection to its paired binary data file. This is the identity
/// that drives SourceKey deduplication. Remote sources bypass QFileInfo
/// entirely (see isRemoteRasterSource).
QString normalizeRasterPath( const QString &rawPath )
{
  if ( rawPath.isEmpty() )
    return rawPath;

  if ( isRemoteRasterSource( rawPath ) )
    return GdalRasterSourceProvider::normalizeRemoteRasterSource( rawPath );

  // An explicitly selected container member (R30-T03 WP07) canonicalizes the
  // CONTAINER inside the spelling; the member selector is identity, not a
  // filesystem object, so QFileInfo must never see the whole spelling.
  const SubdatasetSpelling subdataset = parseSubdatasetSpelling( rawPath );
  if ( subdataset.valid )
    return canonicalSubdatasetSpelling( subdataset, rawPath );

  const QString enviResolved = resolveEnviDataPath( rawPath );
  const QFileInfo info( enviResolved );
  const QString canonical = info.canonicalFilePath();
  if ( !canonical.isEmpty() )
    return canonical;
  // Missing file: anchor on the canonical parent directory so alternate
  // spellings of the same not-yet-existing file share one SourceKey with the
  // canonical path it will get once it appears (raw-absolute fallback would
  // register the materialized file twice — risk A1).
  const QString parentCanonical = info.dir().canonicalPath();
  if ( !parentCanonical.isEmpty() )
    return parentCanonical + QLatin1Char( '/' ) + info.fileName();
  return info.absoluteFilePath();
}

} // namespace

/// Definition of the shared parser declared in the header. The container
/// path is quoted; the member selector runs to the end (an HDF5 group path
/// may itself contain colons).
SubdatasetSpelling parseSubdatasetSpelling( const QString &path )
{
  SubdatasetSpelling spelling;
  const int colon = path.indexOf( QLatin1Char( ':' ) );
  if ( colon <= 0 )
    return spelling;
  const QString rest = path.mid( colon + 1 );
  if ( !rest.startsWith( QLatin1Char( '"' ) ) )
    return spelling;
  const int closing = rest.indexOf( QLatin1Char( '"' ), 1 );
  if ( closing <= 1 )
    return spelling;
  const QString container = rest.mid( 1, closing - 1 );
  // The selector must be non-empty and follow the closing quote with ':'.
  if ( closing + 1 >= rest.size() || rest[closing + 1] != QLatin1Char( ':' ) )
    return spelling;
  spelling.member = rest.mid( closing + 2 );
  if ( spelling.member.isEmpty() )
    return spelling;
  spelling.container = container;
  spelling.valid = true;
  return spelling;
}

QString GdalRasterSourceProvider::normalizeRemoteRasterSource( const QString &path )
{
  if ( path.startsWith( QLatin1String( "http://" ), Qt::CaseInsensitive ) ||
       path.startsWith( QLatin1String( "https://" ), Qt::CaseInsensitive ) )
    return QStringLiteral( "/vsicurl/" ) + path;
  return path;
}

bool GdalRasterSourceProvider::supports( const SourceDescriptor &source ) const
{
  // An explicit provider hint must match this adapter, or be left empty.
  if ( !source.providerKey.isEmpty() &&
       source.providerKey != QStringLiteral( "gdal" ) &&
       source.providerKey != QStringLiteral( "raster" ) )
  {
    return false;
  }

  const QString suffix = rasterSuffix( source.canonicalSource );
  if ( rasterExtensions().contains( suffix ) )
    return true;

  // An explicitly selected container member (`NETCDF:"file.nc":variable`) is
  // a raster source in its own right (R30-T03 WP07): GDAL opens the spelling
  // directly and the member's own grid/bands become the asset structure.
  if ( parseSubdatasetSpelling( source.canonicalSource ).valid )
    return true;

  // Remote raster sources (STAC COGs, presigned URLs, extension-less asset
  // endpoints): skip the local ENVI-sibling existence probe and admit the
  // source so resolve() can content-probe (or defer the network open).
  // Known vector suffixes stay unclaimed here: the OGR provider owns the
  // honest "remote vector unsupported" refusal instead of a Missing Raster.
  static const QStringList kVectorSuffixes{
    QStringLiteral( "geojson" ), QStringLiteral( "json" ), QStringLiteral( "shp" ),
    QStringLiteral( "gpkg" ), QStringLiteral( "kml" ), QStringLiteral( "gml" ),
    QStringLiteral( "tab" ), QStringLiteral( "mif" ), QStringLiteral( "csv" ),
    QStringLiteral( "geoparquet" ),
  };
  if ( isRemoteRasterSource( source.canonicalSource ) )
    return !kVectorSuffixes.contains( suffix );

  // Extensionless ENVI binary (GF_1 + GF_1.HDR) is also a local raster.
  return suffix.isEmpty() && hasEnviHeaderSibling( source.canonicalSource );
}

Result<internal::ResolvedSource> GdalRasterSourceProvider::resolve(
  const SourceDescriptor &source ) const
{
  const QString normalizedPath = normalizeRasterPath( source.canonicalSource );
  const bool remote = isRemoteRasterSource( normalizedPath );

  internal::ResolvedSource resolved;
  resolved.kind = AssetKind::Raster;
  resolved.storageKind = remote ? StorageKind::Remote : StorageKind::File;
  resolved.canonicalSource = normalizedPath;
  resolved.canonicalProviderKey = QStringLiteral( "gdal" );

  // Offline gate (goal D7): refuse network sources with a typed diagnostic
  // instead of letting GDAL probe them (the deny config also makes any open
  // that slips through fail fast — see offline_gate.cpp). offline::
  // isRemoteTarget only classifies the outermost prefix, so a container
  // spelling (/vsizip//vsicurl/…) must be judged by the unwrapped form too.
  if ( remote && offline::enabled() &&
       ( offline::isRemoteTarget( normalizedPath ) ||
         isNetworkRasterSource( normalizedPath ) ) )
  {
    resolved.state = AssetState::Missing;
    resolved.capabilities = AssetCapability::Relocatable;
    return Result<internal::ResolvedSource>::success(
      std::move( resolved ),
      { Diagnostic{ QStringLiteral( "source.offline_refused" ),
                    offline::refusalMessage( normalizedPath ),
                    DiagnosticSeverity::Warning } } );
  }

  if ( remote )
  {
    QString urlText = normalizedPath;
    if ( urlText.startsWith( QLatin1String( "/vsicurl/" ), Qt::CaseInsensitive ) )
      urlText = urlText.mid( QStringLiteral( "/vsicurl/" ).size() );
    resolved.displayName = QUrl( urlText ).fileName();
    if ( resolved.displayName.isEmpty() )
      resolved.displayName = QFileInfo( QUrl( urlText ).path() ).completeBaseName();
  }
  else
  {
    // An explicitly selected container member (WP07) displays as the member
    // of its container, never as the raw spelling's would-be "suffix".
    const SubdatasetSpelling subdataset = parseSubdatasetSpelling( normalizedPath );
    if ( subdataset.valid )
    {
      resolved.displayName = QFileInfo( subdataset.container ).completeBaseName()
                             + QLatin1Char( ':' ) + subdataset.member;
    }
    else
    {
      resolved.displayName = QFileInfo( normalizedPath ).completeBaseName();
    }
  }

  // A subdataset spelling never names a filesystem object — existence is the
  // CONTAINER's, already anchored by normalizeRasterPath; the member itself
  // is validated by the GDAL open below.
  const SubdatasetSpelling resolvedSubdataset =
    parseSubdatasetSpelling( normalizedPath );
  if ( !remote && !resolvedSubdataset.valid )
  {
    const QFileInfo info( normalizedPath );
    if ( !info.exists() || !info.isFile() )
    {
      resolved.state = AssetState::Missing;
      resolved.capabilities = AssetCapability::Relocatable;
      return Result<internal::ResolvedSource>::success( std::move( resolved ) );
    }
  }

  // Project restore and other DataManager mutations run on the application
  // thread. A sync GDALOpen of a dead/expired host costs tens of seconds per
  // asset there (GDAL_HTTP_TIMEOUT + retries). Display re-opens on demand;
  // workers (STAC browser validation) still GDALOpen off-thread.
  if ( remote && isNetworkRasterSource( normalizedPath ) && shouldDeferNetworkRasterOpen() )
  {
    resolved.state = AssetState::Missing;
    resolved.capabilities = AssetCapability::Relocatable;
    return Result<internal::ResolvedSource>::success(
      std::move( resolved ),
      { Diagnostic{ QStringLiteral( "source.deferred_remote_open" ),
                    QStringLiteral( "Remote raster open deferred off the application thread" ),
                    DiagnosticSeverity::Warning } } );
  }

  // Suppress GDAL's stderr noise during probing; we report Missing/Error ourselves.
  ensureGdalRuntime();
  if ( remote )
    configureRemoteHttpDefaults();

  // OCR-D-006: http(s)/vsicurl remote opens go through safeRemoteRasterPath
  // (same authority as RemoteDatasetPool). Non-http cloud VSI prefixes keep
  // the historical direct open under the process network policy hooks.
  QString openPath = normalizedPath;
  if ( remote && isNetworkRasterSource( normalizedPath ) )
  {
    // #2790: the safe-open gate must not key on the OUTERMOST spelling only —
    // composite VSI chains (/vsizip//vsicurl/http://…, /vsitar/…) carry the
    // URL innermost and used to walk straight past every check below into a
    // raw GDALOpen. Unwrap by locating the last http(s) marker in the whole
    // chain: the URL is always the innermost component, and the host — the
    // only part the private check needs — is unaffected by whatever
    // archive-member path may trail it.
    const QString lowerPath = normalizedPath.toLower();
    int urlPos = lowerPath.lastIndexOf( QLatin1String( "https://" ) );
    const int httpPos = lowerPath.lastIndexOf( QLatin1String( "http://" ) );
    if ( httpPos > urlPos )
      urlPos = httpPos;
    // A LEADING /vsicurl/ or /vsicurl_streaming/ wrapper is the flat case the
    // safe-open path already handles — "nested" means further wrappers
    // (zip/tar/gzip/…) sit outside or inside the chain.
    constexpr qsizetype kStreamingLen = static_cast<qsizetype>( sizeof( "/vsicurl_streaming/" ) ) - 1;
    constexpr qsizetype kVsicurlLen = static_cast<qsizetype>( sizeof( "/vsicurl/" ) ) - 1;
    const bool leadingStreaming = normalizedPath.startsWith( QLatin1String( "/vsicurl_streaming/" ), Qt::CaseInsensitive );
    const bool leadingVsicurl = normalizedPath.startsWith( QLatin1String( "/vsicurl/" ), Qt::CaseInsensitive );
    const bool flatVsicurl = ( leadingStreaming && urlPos == kStreamingLen )
                             || ( leadingVsicurl && urlPos == kVsicurlLen );
    const bool vsiWrapped = normalizedPath.startsWith( QLatin1String( "/vsi" ), Qt::CaseInsensitive );
    const bool nestedHttp = urlPos > 0 && vsiWrapped && !flatVsicurl;
    const bool flatHttp =
      normalizedPath.startsWith( QLatin1String( "http://" ), Qt::CaseInsensitive )
      || normalizedPath.startsWith( QLatin1String( "https://" ), Qt::CaseInsensitive )
      || leadingVsicurl
      || leadingStreaming;
    if ( flatHttp || nestedHttp )
    {
      const QString innerUrl = nestedHttp ? normalizedPath.mid( urlPos ) : normalizedPath;
      // Always refuse private/loopback/cloud-metadata (deny-by-default), even
      // when the process policy is off — matches safeRemoteRasterPath.
      if ( sicnu::geo::offline::isPrivateHost( innerUrl.toStdString() ) )
      {
        resolved.state = AssetState::Missing;
        resolved.capabilities = AssetCapability::Relocatable;
        return Result<internal::ResolvedSource>::success(
          std::move( resolved ),
          { Diagnostic{ QStringLiteral( "remote.open.private_target" ),
                        QStringLiteral( "private/loopback/cloud-metadata remote raster refused" ),
                        DiagnosticSeverity::Warning } } );
      }
      // When the process policy is engaged (or a cache is already installed),
      // open only through the guarded safe path. Otherwise keep the
      // historical /vsicurl/ spelling for library callers that have not
      // engaged the policy (tests / embedders); desktop always engages it.
      if ( sicnu::geo::offline::blockPrivateNetworks()
           || sicnu::geo::RemoteRangeCache::installed() )
      {
        if ( nestedHttp )
        {
          // A composite chain cannot be rewritten onto the cache path
          // (which bytes belong to the archive is unknowable before the
          // central directory is read). With the process policy engaged the
          // inner /vsicurl/ fetch is re-routed through the guarded transport
          // at the VSI layer, so the direct composite open is the guarded
          // open; with only the cache installed the chain would ride GDAL's
          // own unguarded handler — refuse closed instead.
          if ( !sicnu::geo::offline::blockPrivateNetworks() )
          {
            resolved.state = AssetState::Missing;
            resolved.capabilities = AssetCapability::Relocatable;
            return Result<internal::ResolvedSource>::success(
              std::move( resolved ),
              { Diagnostic{ QStringLiteral( "remote.open.guard_unavailable" ),
                            QStringLiteral( "composite VSI remote path cannot ride the guarded transport without the process policy" ),
                            DiagnosticSeverity::Warning } } );
          }
        }
        else
        {
          sicnu::geo::network_policy::ensureGuardedRangeCacheInstalled();
          // #2791: safeRemoteRasterPath only strips the plain /vsicurl/
          // prefix — feeding it the streaming spelling made every legitimate
          // public streaming source bounce off the scheme gate. Strip it here;
          // the range cache materializes full random access anyway, so nothing
          // streaming-specific is lost through the guarded path.
          QString safeInput = normalizedPath;
          if ( safeInput.startsWith( QLatin1String( "/vsicurl_streaming/" ), Qt::CaseInsensitive ) )
            safeInput = safeInput.mid( kStreamingLen );
          const auto safe =
            sicnu::geo::remote::safeRemoteRasterPath( safeInput.toStdString() );
          if ( !safe.ok() )
          {
            resolved.state = AssetState::Missing;
            resolved.capabilities = AssetCapability::Relocatable;
            return Result<internal::ResolvedSource>::success(
              std::move( resolved ),
              { Diagnostic{ QString::fromUtf8( safe.code() ),
                            QString::fromStdString( safe.message ),
                            DiagnosticSeverity::Warning } } );
          }
          openPath = QString::fromStdString( safe.path );
        }
      }
    }
  }

  CPLPushErrorHandler( CPLQuietErrorHandler );
  GDALDatasetH dataset = GDALOpen( openPath.toUtf8().constData(), GA_ReadOnly );
  CPLPopErrorHandler();

  if ( dataset == nullptr )
  {
    // A remote source that cannot be opened right now is Missing (unreachable
    // host, expired link), not a hard Error: display re-resolves on demand.
    resolved.state = remote ? AssetState::Missing : AssetState::Error;
    resolved.capabilities = AssetCapability::Relocatable;
    return Result<internal::ResolvedSource>::success(
      std::move( resolved ),
      { Diagnostic{ QStringLiteral( "source.unreadable" ),
                    remote ? QStringLiteral( "GDAL could not open the remote raster source" )
                           : QStringLiteral( "GDAL could not open the raster source" ),
                    DiagnosticSeverity::Warning } } );
  }

  // Structural metadata only — no histogram/statistics computed here.
  resolved.state = AssetState::Ready;
  resolved.capabilities = AssetCapability::Renderable | AssetCapability::ReadablePixels |
                          AssetCapability::BandMetadata | AssetCapability::BandStatistics |
                          AssetCapability::Relocatable;

  RasterStructure structure;
  if ( GDALDriverH driver = GDALGetDatasetDriver( dataset ) )
    structure.driverName = QString::fromUtf8( GDALGetDriverShortName( driver ) );
  structure.width = GDALGetRasterXSize( dataset );
  structure.height = GDALGetRasterYSize( dataset );
  structure.bandCount = GDALGetRasterCount( dataset );
  structure.crsWkt = QString::fromUtf8( GDALGetProjectionRef( dataset ) );

  structure.hasGeoTransform =
    GDALGetGeoTransform( dataset, structure.geoTransform.data() ) == CE_None;
  if ( structure.hasGeoTransform )
  {
    const auto corner = [&]( double pixelX, double pixelY ) {
      const auto &transform = structure.geoTransform;
      return std::array<double, 2>{
        transform[0] + pixelX * transform[1] + pixelY * transform[2],
        transform[3] + pixelX * transform[4] + pixelY * transform[5] };
    };
    const std::array<std::array<double, 2>, 4> corners{
      corner( 0.0, 0.0 ),
      corner( structure.width, 0.0 ),
      corner( 0.0, structure.height ),
      corner( structure.width, structure.height ),
    };
    structure.extent.minimumX = corners.front()[0];
    structure.extent.maximumX = corners.front()[0];
    structure.extent.minimumY = corners.front()[1];
    structure.extent.maximumY = corners.front()[1];
    for ( const auto &point : corners )
    {
      structure.extent.minimumX = std::min( structure.extent.minimumX, point[0] );
      structure.extent.maximumX = std::max( structure.extent.maximumX, point[0] );
      structure.extent.minimumY = std::min( structure.extent.minimumY, point[1] );
      structure.extent.maximumY = std::max( structure.extent.maximumY, point[1] );
    }
    structure.extent.valid = true;
  }

  structure.bands.reserve( structure.bandCount );
  for ( int bandNumber = 1; bandNumber <= structure.bandCount; ++bandNumber )
  {
    GDALRasterBandH band = GDALGetRasterBand( dataset, bandNumber );
    if ( band == nullptr )
      continue;

    RasterBandStructure bandStructure;
    bandStructure.number = bandNumber;
    bandStructure.dataType =
      QString::fromUtf8( GDALGetDataTypeName( GDALGetRasterDataType( band ) ) );
    int hasNoData = 0;
    const double noData = GDALGetRasterNoDataValue( band, &hasNoData );
    if ( hasNoData )
      bandStructure.noDataValue = noData;
    bandStructure.colorInterpretation = QString::fromUtf8(
      GDALGetColorInterpretationName( GDALGetRasterColorInterpretation( band ) ) );
    // Product-stacked rasters carry the semantic role as band metadata; plain
    // rasters leave it Unknown.
    const char *roleItem = GDALGetMetadataItem( band, "SICNU_BAND_ROLE", nullptr );
    if ( roleItem && roleItem[0] )
      bandStructure.role = bandRoleFromString( QString::fromUtf8( roleItem ) );
    structure.bands.append( std::move( bandStructure ) );
  }
  resolved.structure = std::move( structure );

  GDALClose( dataset );
  return Result<internal::ResolvedSource>::success( std::move( resolved ) );
}

} // namespace sicnu::data::providers
