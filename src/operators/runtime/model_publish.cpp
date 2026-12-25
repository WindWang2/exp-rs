// src/operators/runtime/model_publish.cpp — the shared provenance publish
// authority for the model runtime lanes (see the header for the contract).
#include "operators/runtime/model_publish.h"

#include "geospatial/util/atomic_fs.h"
#include "operators/framework/rs_operator_error.h"
#include "platform/portable.h"
#include "runtime/observability/fault_point.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <ogr_spatialref.h>

#include <json/json.h>

#include <atomic>
#include <mutex>
#include <set>
#include <string>

#if !defined(Q_OS_WIN)
#include <sys/stat.h>
#endif

namespace sicnu::operators::runtime {

namespace {
/// Publish occupancy fence: one guard per canonical final path per process
/// (see PublishFenceLease in the header). Guards the WHOLE guard lifetime —
/// adoption included, which is exactly the window a second guard would
/// corrupt by adopting the parked product back.
std::mutex g_publishFenceMutex;
std::set<std::string> g_publishFences;

/// Case-flips the first alphabetic character of the last path component.
/// Empty when the component carries no letter (nothing to flip) — the probe
/// then reports "unknown" and the key is NOT folded: the miss direction is
/// conservative (two spellings of one artifact on a case-insensitive mount
/// keep distinct fences), never a false merge of distinct files.
QString flipLastComponentCase( const QString &path )
{
  const int start = path.lastIndexOf( QLatin1Char( '/' ) ) + 1;
  for ( int i = start; i < path.size(); ++i )
  {
    const QChar c = path.at( i );
    if ( c.isLetter() )
    {
      QString flipped = path;
      flipped[i] = c.isUpper() ? c.toLower() : c.toUpper();
      return flipped;
    }
  }
  return {};
}

/// True when the filesystem holding @p existingPath treats case-distinct
/// spellings as the same file. Probed, never assumed from the OS: on POSIX a
/// case-flipped spelling of the path that stats to the SAME file (st_dev +
/// st_ino) is the ground truth — a case-sensitive filesystem misses or hits a
/// genuinely different file, so it is never folded.
bool pathIsCaseInsensitive( const QString &existingPath )
{
#if defined(Q_OS_WIN)
  // Windows volume filesystems (NTFS/FAT/exFAT) are case-insensitive by
  // default; per-directory case-sensitive directories are exotic enough to
  // trade away here for the alias protection everywhere else.
  Q_UNUSED( existingPath )
  return true;
#else
  struct stat probe{};
  if ( ::stat( QFile::encodeName( existingPath ).constData(), &probe ) != 0 )
    return false;
  const QString flipped = flipLastComponentCase( existingPath );
  if ( flipped.isEmpty() )
    return false;
  struct stat alias{};
  if ( ::stat( QFile::encodeName( flipped ).constData(), &alias ) != 0 )
    return false;
  return probe.st_dev == alias.st_dev && probe.st_ino == alias.st_ino;
#endif
}
} // namespace

std::string canonicalPublishFenceKey( const QString &finalPath )
{
  // #1388(a): platform-true absolutization FIRST. The previous anchor
  // (QFileInfo::absoluteFilePath → QDir::currentPath) knows only the
  // current drive's CWD on Windows, so drive-relative spellings
  // ("C:out\model.onnx") folded onto the DRIVE ROOT and
  // rooted-but-driveless spellings ("\out\...") anchored at whatever
  // drive the process happened to be on — false merges and fence misses.
  QString key = QDir::cleanPath(
    QString::fromStdString( sicnu::portable::absolutePathUtf8( finalPath.toStdString() ) ) );
  QString cursor = key;
  QString tail;
  for ( ;; )
  {
    QFileInfo info( cursor );
    if ( info.exists() )
    {
      const QString canonical = info.canonicalFilePath();
      if ( !canonical.isEmpty() )
        cursor = canonical;
      break;
    }
    const int slash = cursor.lastIndexOf( QLatin1Char( '/' ) );
    if ( slash <= 0 )
      break;
    tail.prepend( cursor.mid( slash ) );
    cursor.truncate( slash );
  }
  key = tail.isEmpty() ? cursor : cursor + tail;
  // #1388(b): derive the case-fold decision from the filesystem that will
  // GOVERN the leaf name, not from one arbitrary ancestor. Probe a real
  // directory entry on that filesystem: the target itself when it already
  // exists, else a CHILD of the deepest existing ancestor (an entry inside
  // it lives on the fs that will hold the published leaf — a mount
  // boundary at the ancestor itself cannot mislead the probe), falling
  // back to the ancestor's own name when it has no children. No observable
  // entry means the miss direction stays conservative: two spellings keep
  // distinct fences, never a false merge of distinct files.
  QString probePath;
  if ( QFileInfo( key ).exists() )
  {
    probePath = key;
  }
  else
  {
    QString ancestor = QFileInfo( key ).path();
    while ( ancestor.size() > 1 && !QFileInfo( ancestor ).exists() )
    {
      const int slash = ancestor.lastIndexOf( QLatin1Char( '/' ) );
      if ( slash <= 0 )
        break;
      ancestor.truncate( slash < 1 ? 1 : slash );
    }
    if ( QFileInfo( ancestor ).exists() )
    {
      const QDir dir( ancestor );
      const QStringList entries =
        dir.entryList( QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot );
      probePath = entries.isEmpty() ? ancestor : dir.filePath( entries.front() );
    }
  }
  if ( !probePath.isEmpty() && pathIsCaseInsensitive( probePath ) )
    key = key.toLower();
  return key.toStdString();
}

PublishFenceLease::PublishFenceLease( const QString &finalPath )
{
  m_key = canonicalPublishFenceKey( finalPath );
  {
    std::lock_guard<std::mutex> fenceLock( g_publishFenceMutex );
    if ( !g_publishFences.insert( m_key ).second )
      throw RSOperatorError( ErrorCode::AlreadyRunning,
                             "another publish is already in progress for "
                               + finalPath.toStdString() );
  }
  // R24-B: the in-process set only fenced THIS process — two CLI processes
  // (or GUI + CLI) publishing the same artifact could interleave their
  // park/swap/adopt windows and destroy each other's previous product
  // exactly the way two threads could before the fence existed. A QLockFile
  // on the fence key extends the SAME lease across processes; a lock held
  // by a LIVE peer refuses typed. Failure to acquire rolls the in-process
  // registration back first so this attempt leaves no trace.
  const QFileInfo keyInfo( QString::fromStdString( m_key ) );
  m_lock = std::make_unique<QLockFile>(
    keyInfo.path() + QLatin1Char( '/' ) + QLatin1Char( '.' ) + keyInfo.fileName()
      + QStringLiteral( ".publish.lock" ) );
  // staleLockTime bounds the FOREIGN-HOST fallback (R1 review): pid
  // liveness is only verifiable for local-host locks, so a crash on shared
  // storage (NAS) would otherwise block the artifact forever. A live LOCAL
  // holder is never stolen — its pid keeps the lock alive regardless of
  // age; 6h only adopts locks whose owner cannot be probed at all.
  m_lock->setStaleLockTime( 6 * 60 * 60 * 1000 );
  if ( !m_lock->tryLock( 250 ) )
  {
    std::lock_guard<std::mutex> fenceLock( g_publishFenceMutex );
    g_publishFences.erase( m_key );
    throw RSOperatorError( ErrorCode::AlreadyRunning,
                           "another publish is already in progress for "
                             + finalPath.toStdString() );
  }
  m_held = true;
}

PublishFenceLease::~PublishFenceLease()
{
  if ( !m_held )
    return;
  if ( m_lock )
    m_lock->unlock(); // releases AND removes the cross-process lock file
  std::lock_guard<std::mutex> fenceLock( g_publishFenceMutex );
  g_publishFences.erase( m_key );
}

QString uniqueStagePath( const QString &finalPath )
{
  static std::atomic<unsigned long long> nextToken{ 0 };
  return QStringLiteral( "%1.%2x%3.tmp~" )
    .arg( finalPath, QString::number( sicnu::portable::pid() ),
          QString::number( nextToken.fetch_add( 1 ) ) );
}

void sweepStaleStagePaths( const QString &finalPath )
{
  // Age-gated: only litter older than a day is removed. An unconditional
  // sweep would delete the stage of a CONCURRENT live writer (uniqueness
  // makes concurrent attempts legal — that is the point); a live staged
  // write is minutes at most, so anything a day old is crash litter. Both
  // the raster "<final>.*.tmp~" family and the ensemble's hidden
  // ".<leaf>.*.tmp~" member family are covered.
  const QFileInfo info( finalPath );
  const QDir dir( info.absolutePath() );
  // QDir::Hidden: on POSIX the ensemble's ".<leaf>.*.tmp~" family starts
  // with a dot and is excluded from plain QDir::Files listings (R1 review).
  const QStringList stale = dir.entryList(
    { info.fileName() + QStringLiteral( ".*.tmp~" ),
      QStringLiteral( ".%1.*.tmp~" ).arg( info.fileName() ),
      // Morphology intermediates ride the unique stage name with their own
      // ".morph~" tail (R2 review) — crash litter self-heals with the rest.
      info.fileName() + QStringLiteral( ".*.morph~" ) },
    QDir::Files | QDir::Hidden );
  const QDateTime cutoff = QDateTime::currentDateTime().addDays( -1 );
  for ( const QString &name : stale )
  {
    const QFileInfo entry( dir.filePath( name ) );
    const QDateTime modified = entry.lastModified();
    if ( modified.isValid() && modified <= cutoff )
      QFile::remove( dir.filePath( name ) );
  }
}

std::string crsDisplayName( const QString &wkt )
{
  if ( wkt.trimmed().isEmpty() )
    return {};
  OGRSpatialReference srs;
  if ( srs.SetFromUserInput( wkt.toUtf8().constData() ) == OGRERR_NONE )
  {
    const char *authority = srs.GetAuthorityName( nullptr );
    const char *code = srs.GetAuthorityCode( nullptr );
    if ( authority && code )
      return std::string( authority ) + ":" + code;
  }
  const std::string text = wkt.toStdString();
  if ( text.size() <= 64 )
    return text;
  // Truncate on a safe boundary: never split a UTF-8 multibyte sequence.
  std::size_t cut = 61;
  while ( cut > 0 && ( text[cut] & 0xC0 ) == 0x80 )
    --cut;
  return text.substr( 0, cut ) + "...";
}

/// Shapefile companions for a vector output, optionally carrying a backup
/// suffix. The set is the vector writer's own publish family (dbf/shx/prj/
/// cpg plus the QGIS/shape index riders qpj/sbn/sbx/qix — a republish must
/// never leave a stale CRS override (.qpj) or index next to the new .prj).
/// The suffix is how the BACKUP family names them: companions of
/// "out.shp" with suffix ".det-prev~" are "out.dbf.det-prev~", ... (never
/// classify the backup path by suffix — "out.shp.det-prev~" is not a .shp).
QStringList detectionSidecarsFor( const QString &main, const QString &suffix )
{
  const QFileInfo fi( main );
  if ( fi.suffix().toLower() != QLatin1String( "shp" ) )
    return {};
  const QString base = fi.path() + QLatin1Char( '/' ) + fi.completeBaseName();
  QStringList out;
  for ( const char *ext : { ".dbf", ".shx", ".prj", ".cpg", ".qpj", ".sbn", ".sbx", ".qix" } )
    out << base + ext + suffix;
  return out;
}

void removeWithSidecars( const QString &main )
{
  QFile::remove( main );
  for ( const QString &sidecar : detectionSidecarsFor( main, QString() ) )
    QFile::remove( sidecar );
}

bool publishProvenanceSidecar( const QString &finalPath, const Json::Value &provenance,
                               const char *faultPoint, std::string *error )
{
  // Test-only fault injection (Verification Platform 8.0 pattern): routes
  // through the REAL failure branch so the publish rollback is provable.
  if ( faultPoint && SICNU_FAULT_POINT( faultPoint ) )
  {
    if ( error )
      *error = "failed to publish the provenance sidecar: fault-injected failure";
    return false;
  }
  const QString sidecarPath = finalPath + QStringLiteral( ".prov.json" );
  const QString stagePath = sidecarPath + QStringLiteral( ".stage~" );
  QFile stage( stagePath );
  if ( !stage.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
  {
    if ( error )
      *error = "failed to stage the provenance sidecar: " + stagePath.toStdString();
    return false;
  }
  Json::StreamWriterBuilder builder;
  builder["indentation"] = "  ";
  const std::string text = Json::writeString( builder, provenance );
  const qint64 written = stage.write( text.data(), static_cast<qint64>( text.size() ) );
  stage.close();
  if ( stage.error() != QFileDevice::NoError || written != static_cast<qint64>( text.size() ) )
  {
    stage.remove();
    if ( error )
      *error = "failed to write the provenance sidecar: " + stagePath.toStdString();
    return false;
  }
  // R18-B durability parity with the detection lane (#1174 family): a rename
  // is only as durable as the data beneath it. Without fsync of the staged
  // document (and the parent directory after the swap) a power loss could
  // leave a zero-length or truncated sidecar behind an intact rename — the
  // provenance verifier's mtime ordering would then pass on garbage.
  try
  {
    sicnu::geo::atomic_fs::fsyncFile( stagePath.toStdString() );
  }
  catch ( const std::exception & )
  {
    stage.remove();
    if ( error )
      *error = "failed to flush the provenance sidecar: " + stagePath.toStdString();
    return false;
  }
  QFile::remove( sidecarPath ); // Windows rename does not overwrite
  if ( !QFile::rename( stagePath, sidecarPath ) )
  {
    stage.remove();
    if ( error )
      *error = "failed to publish the provenance sidecar: " + sidecarPath.toStdString();
    return false;
  }
  sicnu::portable::syncDirectoryBestEffortUtf8( QFileInfo( sidecarPath ).absolutePath()
                                                  .toStdString() );
  return true;
}

void DetectionPublishGuard::removeBackupFamily()
{
  // R15-C C13 (review R1 P2): delete the sidecars/companions FIRST and the
  // main backup LAST — the mirror of the park ladder. The ctor's
  // suffix-complete adoption (below) fires only when the MAIN was never
  // parked; with the historical main-first order a crash inside the
  // disarm's partial-deletion window left no main backup while the product
  // at the final path was already the NEW one, and the fold would have
  // stapled the old product's companions (e.g. a stale .prj) onto it. With
  // this order a mid-disarm crash always leaves the main backup present, so
  // the fold stays blocked and the litter is simply incomplete — the next
  // successful publish pre-cleans it.
  for ( const QString &companion : detectionSidecarsFor( m_final, m_backupSuffix ) )
    QFile::remove( companion );
  QFile::remove( m_backup + QStringLiteral( ".prov.json" ) );
  QFile::remove( m_backup );
}

DetectionPublishGuard::DetectionPublishGuard( const QString &finalPath,
                                              const QString &backupSuffix )
    : m_final( finalPath ),
      m_backup( finalPath + backupSuffix ),
      m_backupSuffix( backupSuffix )
{
  // Occupancy fence FIRST (a concurrent guard on the same artifact must
  // be refused typed before any adoption or park touches the path — the
  // detection guard has exactly the "second guard adopts the first's parked
  // pair" corruption window the ProductPublishGuard fence was added for).
  // Acquired in the body (R24-B): a cross-process fence refusal cannot
  // disturb the half-initialized members of a throwing member-init.
  m_fenceLease = std::make_unique<PublishFenceLease>( finalPath );

  // Crash-orphan recovery: a previous run that died between parking the
  // previous product and publishing the new one leaves the final path
  // ABSENT and the backup family present. Adopt the parked product back
  // first — the consumer must not keep staring at a missing product, and
  // this run then parks a consistent state (which disarm() then cleans).
  if ( !QFile::exists( m_final ) && QFile::exists( m_backup ) )
  {
    // Companions and prov restore FIRST, the main file LAST: a crash
    // mid-recovery leaves the main still parked, which is exactly the state
    // the next run's adoption branch re-enters through — every crash suffix
    // is recoverable (mirror of the park ladder). Qt6 QFile::rename refuses
    // to overwrite, so any stray companion/prov left by an interrupted
    // adoption is cleared before its restore — the parked pair's own
    // sidecars must win.
    for ( const QString &companion : detectionSidecarsFor( m_final, QString() ) )
    {
      const QString backupCompanion = companion + m_backupSuffix;
      if ( QFile::exists( backupCompanion ) )
      {
        if ( QFile::exists( companion ) && !QFile::remove( companion ) )
          throw RSOperatorError( ErrorCode::FileNotWritable,
                                 "detection publish could not clear a stale companion "
                                 "during orphan recovery: " + companion.toStdString() );
        if ( !QFile::rename( backupCompanion, companion ) )
          throw RSOperatorError( ErrorCode::FileNotWritable,
                                 "detection publish could not restore a parked companion: "
                                   + companion.toStdString() );
      }
    }
    const QString backupProv = m_backup + QStringLiteral( ".prov.json" );
    if ( QFile::exists( backupProv ) )
    {
      const QString provPath = m_final + QStringLiteral( ".prov.json" );
      if ( QFile::exists( provPath ) && !QFile::remove( provPath ) )
        throw RSOperatorError( ErrorCode::FileNotWritable,
                               "detection publish could not clear a stale provenance "
                               "sidecar during orphan recovery: " + provPath.toStdString() );
      if ( !QFile::rename( backupProv, provPath ) )
        throw RSOperatorError( ErrorCode::FileNotWritable,
                               "detection publish could not restore the parked provenance "
                               "sidecar: " + provPath.toStdString() );
    }
    if ( !QFile::rename( m_backup, m_final ) )
      throw RSOperatorError( ErrorCode::FileNotWritable,
                             "detection publish could not recover the previously parked "
                               "product: " + finalPath.toStdString() );
  }

  m_hadExisting = QFile::exists( m_final );
  if ( !m_hadExisting )
  {
    // A genuine first publish: pre-clean stray backup litter from an
    // interrupted run so it can never resurface or wedge a later park
    // (Windows rename does not overwrite).
    removeBackupFamily();
    return;
  }

  // R15-C C13 (F1): suffix-complete adoption. The park ladder moves the
  // companions FIRST and the main file LAST, so a run killed between those
  // renames leaves the previous product's companions (and, one step later,
  // its provenance sidecar) parked at the backup names while the MAIN file
  // is still at the final path. The adoption branch above is gated on the
  // main being absent, so this suffix reached removeBackupFamily() and
  // DELETED the only copies of the previous product's companions: an
  // unopenable vector (a .shp with no .shx) that still passes provenance
  // verification (the vector output block short-circuits the grid check).
  //
  // The fold is deliberately conservative — it restores ONLY what a mid-park
  // crash can have taken away:
  //   * the main was never parked (no backup main): the product at the final
  //     path is the PREVIOUS one, so a parked member is a crash suffix;
  //   * the member is MISSING at its final name: a parked member whose final
  //     name is already occupied belongs to a COMPLETE product there (the new
  //     one), and the backup is disarm-time litter — folding it back would
  //     tear the new product with the old family.
  // The second gate is what makes the first safe: removeBackupFamily deletes
  // the companions and the prov backup FIRST and the main backup LAST (the
  // mirror of the park ladder, R15-C review R1 P2), so a crash inside the
  // disarm's partial-deletion window ALWAYS leaves the main backup present
  // and this fold stays blocked. Do not "simplify" that removal order back to
  // main-first: the "no main backup + parked companions + a complete product
  // at the final path" state would become reachable again, and the fold would
  // staple the old product's companions onto the new one.
  if ( !QFile::exists( m_backup ) )
  {
    for ( const QString &companion : detectionSidecarsFor( m_final, QString() ) )
    {
      if ( QFile::exists( companion ) )
        continue;
      const QString backupCompanion = companion + m_backupSuffix;
      if ( QFile::exists( backupCompanion ) )
        QFile::rename( backupCompanion, companion );
    }
    const QString strayBackupProv = m_backup + QStringLiteral( ".prov.json" );
    if ( !QFile::exists( m_final + QStringLiteral( ".prov.json" ) )
         && QFile::exists( strayBackupProv ) )
      QFile::rename( strayBackupProv, m_final + QStringLiteral( ".prov.json" ) );
  }

  // Park companions and the provenance sidecar FIRST, the main file LAST:
  // a throwing constructor never runs the destructor, so every park failure
  // rolls back its already-parked predecessors — the previous product stays
  // exactly as it was (never a half-parked, invisible one).
  removeBackupFamily();

  QStringList parkedCompanions;
  for ( const QString &companion : detectionSidecarsFor( m_final, QString() ) )
  {
    if ( !QFile::exists( companion ) )
      continue;
    if ( !QFile::rename( companion, companion + m_backupSuffix ) )
    {
      for ( const QString &parked : parkedCompanions )
        QFile::rename( parked + m_backupSuffix, parked );
      throw RSOperatorError( ErrorCode::FileNotWritable,
                             "detection publish could not back up sidecar: "
                               + companion.toStdString() );
    }
    parkedCompanions << companion;
  }
  const QString provPath = m_final + QStringLiteral( ".prov.json" );
  m_hadProv = QFile::exists( provPath );
  if ( m_hadProv && !QFile::rename( provPath, m_backup + QStringLiteral( ".prov.json" ) ) )
  {
    for ( const QString &parked : parkedCompanions )
      QFile::rename( parked + m_backupSuffix, parked );
    throw RSOperatorError( ErrorCode::FileNotWritable,
                           "detection publish could not back up provenance sidecar: "
                             + finalPath.toStdString() );
  }
  // Main last: the least-likely park to fail, the shortest visibility
  // window for the product.
  if ( !QFile::rename( m_final, m_backup ) )
  {
    for ( const QString &parked : parkedCompanions )
      QFile::rename( parked + m_backupSuffix, parked );
    if ( m_hadProv )
      QFile::rename( m_backup + QStringLiteral( ".prov.json" ), provPath );
    throw RSOperatorError( ErrorCode::FileNotWritable,
                           "detection publish could not back up the previous product: "
                             + finalPath.toStdString() );
  }
}

DetectionPublishGuard::~DetectionPublishGuard()
{
  if ( m_disarmed )
    return;
  // Remove the partial NEW product (main + companions + its prov).
  removeWithSidecars( m_final );
  QFile::remove( m_final + QStringLiteral( ".prov.json" ) );
  if ( !m_hadExisting )
    return;
  // Restore the parked previous product: companions + prov first, the main
  // file LAST — a crash mid-restore leaves the main parked, i.e. exactly
  // the state the next run's adoption branch re-enters through.
  for ( const QString &companion : detectionSidecarsFor( m_final, QString() ) )
  {
    const QString backupCompanion = companion + m_backupSuffix;
    if ( QFile::exists( backupCompanion ) )
      QFile::rename( backupCompanion, companion );
  }
  const QString backupProv = m_backup + QStringLiteral( ".prov.json" );
  if ( QFile::exists( backupProv ) )
    QFile::rename( backupProv, m_final + QStringLiteral( ".prov.json" ) );
  QFile::rename( m_backup, m_final );
}

void DetectionPublishGuard::disarm()
{
  m_disarmed = true;
  // Drop the whole backup family unconditionally (idempotent removes): an
  // adopted crash orphan must be cleaned exactly like a live backup.
  removeBackupFamily();
}

void ProductPublishGuard::removeBackupFamily()
{
  // R15-C C13 (review R1 P2, mirror of DetectionPublishGuard): the prov
  // backup goes FIRST, the main backup LAST. Window C's adoption (below)
  // requires the main backup to be ABSENT and the sidecar to be missing at
  // the final path; with the historical main-first order a crash inside the
  // disarm's partial-deletion window produced exactly that shape while the
  // final product was already the NEW one — folding the parked sidecar back
  // would staple a stale sidecar onto it. With this order a mid-disarm crash
  // always leaves the main backup present, so Window C stays blocked.
  QFile::remove( m_backup + QStringLiteral( ".prov.json" ) );
  QFile::remove( m_backup );
}

ProductPublishGuard::ProductPublishGuard( const QString &finalPath, const QString &backupSuffix,
                                          const char *parkFaultPoint,
                                          const QString &stageForCleanup )
    : m_final( finalPath ),
      m_backup( finalPath + backupSuffix ),
      m_stageForCleanup( stageForCleanup )
{
  // Occupancy fence FIRST (declared first member, released last — after the
  // restore completed). Acquired in the body (R24-B) so a fence refusal —
  // including the new CROSS-PROCESS refusal — can still honor the documented
  // stageForCleanup contract: a throwing member-init never ran the ctor
  // body, so the freshly written stage file leaked on exactly the
  // fence-contention path the header promises to clean.
  try
  {
    m_fenceLease = std::make_unique<PublishFenceLease>( finalPath );
  }
  catch ( ... )
  {
    if ( !m_stageForCleanup.isEmpty() )
      QFile::remove( m_stageForCleanup );
    throw;
  }

  const QString provPath = m_final + QStringLiteral( ".prov.json" );
  const QString backupProv = m_backup + QStringLiteral( ".prov.json" );
  // Every throw path below must not leave the freshly written stage behind
  // (a throwing constructor never runs the destructor — same stage cleanup
  // the inline park ladders this guard replaced performed).
  const auto fail = [ & ]( const char *what ) {
    if ( !m_stageForCleanup.isEmpty() )
      QFile::remove( m_stageForCleanup );
    throw RSOperatorError( ErrorCode::FileNotWritable,
                           std::string( what ) + finalPath.toStdString() );
  };

  // Crash-orphan recovery (mirror of DetectionPublishGuard's adoption): the
  // two half-published states a killed run leaves are folded back to the
  // last PUBLISHED pair before anything else touches the path. Sidecar
  // restore always precedes the main restore so a crash mid-adoption leaves
  // the main parked — exactly the state the next run's adoption re-enters.
  const bool finalPresent = QFile::exists( m_final );
  const bool backupPresent = QFile::exists( m_backup );
  if ( !finalPresent && backupPresent )
  {
    // Window A: crash between the main park and the swap. Restore the parked
    // sidecar (when one was parked) and the product. A sidecar on the final
    // path with no parked counterpart is the interrupted-adoption re-entry
    // (restored by a run that died mid-adoption, before the main rename):
    // it IS the parked product's own sidecar, so it stays — leaving it pairs
    // the restored product with exactly what it was published with.
    if ( QFile::exists( backupProv ) )
    {
      // Qt6 QFile::rename refuses to overwrite (measured on this platform,
      // not a Windows-only quirk): the stray prov MUST be cleared first or
      // the parked pair's own sidecar silently never restores. Every step is
      // checked so a failed clear/rename never staples the wrong sidecar onto
      // a recovered product (#2159).
      if ( QFile::exists( provPath ) && !QFile::remove( provPath ) )
        fail( "publish could not clear the unpublished provenance sidecar during "
              "orphan recovery: " );
      if ( !QFile::rename( backupProv, provPath ) )
        fail( "publish could not restore the parked provenance sidecar: " );
    }
    if ( !QFile::rename( m_backup, m_final ) )
      fail( "publish could not recover the previously parked product: " );
  }
  else if ( finalPresent && backupPresent && !QFile::exists( provPath )
            && QFile::exists( backupProv ) )
  {
    // Window B: crash between the swap and the sidecar publish — the file on
    // the final path never completed publication (no sidecar), while the
    // parked pair is the last complete one. Adopt the parked pair. The
    // unpublished main must be GONE before its sidecar is restored, or the
    // stale sidecar is stapled onto a product that was never published (the
    // next publish then deletes the last published main).
    if ( QFile::exists( m_final ) && !QFile::remove( m_final ) )
      fail( "publish could not clear the unpublished product during orphan recovery: " );
    if ( !QFile::rename( backupProv, provPath ) )
      fail( "publish could not restore the parked provenance sidecar: " );
    if ( !QFile::rename( m_backup, m_final ) )
      fail( "publish could not recover the previously parked product: " );
  }
  else if ( finalPresent && !backupPresent && !QFile::exists( provPath )
            && QFile::exists( backupProv ) )
  {
    // Window C (R15-C C13 / F2): crash between the sidecar park and the main
    // park. The ladder parks the sidecar FIRST and the main LAST, so this
    // suffix leaves the previous (complete) product at the final path with
    // its sidecar's ONLY copy parked at the backup name. Neither adoption
    // branch above matches (the backup MAIN is absent), so this state used to
    // reach removeBackupFamily() and destroy the parked sidecar — a later
    // failure then restored the product WITHOUT its sidecar, downgrading a
    // verified product to MissingSidecar. Fold the parked sidecar back so the
    // pair is whole again; the park ladder below then re-parks it.
    //
    // The sidecar must be ABSENT at the final path: a sidecar that IS there
    // belongs to a published (new) product, and the parked one is disarm-time
    // litter — folding it back would staple a stale sidecar onto the new
    // product.
    if ( !QFile::rename( backupProv, provPath ) )
      fail( "publish could not fold the parked provenance sidecar back: " );
  }

  // Refuse a directory target BEFORE parking: QFile::exists() is true for
  // directories and rename(2) would move a directory to m_backup, letting a
  // later rename() drop a raster onto the vacated name and report success.
  // Refusing typed keeps an existing directory intact and fails closed.
  if ( QFileInfo( m_final ).isDir() )
    fail( "publish target path is a directory: " );

  m_hadExisting = QFile::exists( m_final );
  if ( !m_hadExisting )
  {
    // A genuine first publish: pre-clean stray backup litter from an
    // interrupted run so it can never resurface or wedge a later park
    // (Windows rename does not overwrite).
    removeBackupFamily();
    return;
  }

  // Park the provenance sidecar FIRST, the main file LAST: a park failure
  // rolls back its already-parked predecessor, and the least-likely park to
  // fail (the main rename) opens the shortest visibility window.
  removeBackupFamily();
  m_hadProv = QFile::exists( provPath );
  if ( m_hadProv && !QFile::rename( provPath, backupProv ) )
    fail( "publish could not back up the previous provenance sidecar: " );
  const bool parkFailed = ( parkFaultPoint && SICNU_FAULT_POINT( parkFaultPoint ) )
                          || !QFile::rename( m_final, m_backup );
  if ( parkFailed )
  {
    if ( m_hadProv )
      QFile::rename( backupProv, provPath );
    fail( "publish could not back up the previous product: " );
  }
}

ProductPublishGuard::~ProductPublishGuard()
{
  if ( m_disarmed )
    return;
  // Remove the partial NEW product and its sidecar, then restore the parked
  // previous pair — sidecar first, the main file LAST: a crash mid-restore
  // leaves the main parked, i.e. exactly the state the next run's adoption
  // branch re-enters through.
  QFile::remove( m_final );
  QFile::remove( m_final + QStringLiteral( ".prov.json" ) );
  if ( m_hadExisting )
  {
    const QString provPath = m_final + QStringLiteral( ".prov.json" );
    const QString backupProv = m_backup + QStringLiteral( ".prov.json" );
    if ( m_hadProv && QFile::exists( backupProv ) )
      QFile::rename( backupProv, provPath );
    QFile::rename( m_backup, m_final );
  }
  // The fence releases LAST (declared-first member, destroyed last): the
  // restore above must complete while the path is still exclusively held.
}

void ProductPublishGuard::publishStaged( const QString &stagePath, const char *swapFaultPoint,
                                         const std::string &errorWhat )
{
  // R18-B durability parity with the detection lane: the staged raster must
  // be on disk before the rename makes it the product — the streaming writer
  // only close()d it. Flush failures abort BEFORE any park/swap state changes
  // (the staged file is still removable litter).
  try
  {
    sicnu::geo::atomic_fs::fsyncFile( stagePath.toStdString() );
  }
  catch ( const std::exception & )
  {
    QFile::remove( stagePath );
    throw RSOperatorError( ErrorCode::FileNotWritable, errorWhat );
  }
  const bool swapFailed = ( swapFaultPoint && SICNU_FAULT_POINT( swapFaultPoint ) )
                          || !QFile::rename( stagePath, m_final );
  if ( swapFailed )
  {
    QFile::remove( stagePath );
    throw RSOperatorError( ErrorCode::FileNotWritable, errorWhat );
  }
  sicnu::portable::syncDirectoryBestEffortUtf8(
    QFileInfo( m_final ).absolutePath().toStdString() );
}

void ProductPublishGuard::disarm()
{
  m_disarmed = true;
  // Drop the backup family unconditionally (idempotent removes): an adopted
  // crash orphan must be cleaned exactly like a live backup.
  removeBackupFamily();
}

Json::Value buildDetectionProvenance( const ModelInfo &model, const ModelRuntimePtr &runtime,
                                      const DetectionTileStats &stats )
{
  Json::Value prov( Json::objectValue );
  prov["schema"] = "exp-rs-prov/1";

  Json::Value modelJson( Json::objectValue );
  modelJson["name"] = model.name;
  if ( !model.id.empty() )
    modelJson["id"] = model.id;
  if ( !model.modelVersion.empty() )
    modelJson["version"] = model.modelVersion;
  modelJson["identity_tag"] = model.identityTag();
  if ( !model.contentDigest.empty() )
    modelJson["content_digest"] = model.contentDigest;
  // The whole-package digest when the model ships one (Platform 9.0 M7/M8).
  if ( !model.packageDigest.empty() )
    modelJson["package_digest"] = model.packageDigest;
  modelJson["framework"] = model.framework;
  // Task intent travels with the identity (the scene artifact records the
  // same field): the sidecar names WHAT KIND of product this is.
  if ( !model.task.empty() )
    modelJson["task"] = model.task;
  if ( !model.sourceManifest.empty() )
    modelJson["source_manifest"] = model.sourceManifest;
  if ( !model.license.empty() )
    modelJson["license"] = model.license;
  prov["model"] = modelJson;

  Json::Value execution( Json::objectValue );
  if ( runtime )
  {
    execution["backend"] = runtime->backendName();
    execution["device"] = runtime->deviceName();
    // Platform 9.0 (M8) execution identity — honest-and-possibly-absent.
    const ProviderRuntimeDetails details = runtime->providerDetails();
    if ( !details.executionProvider.empty() )
      execution["execution_provider"] = details.executionProvider;
    if ( !details.runtimeVersion.empty() )
      execution["runtime_version"] = details.runtimeVersion;
  }
  execution["tile_size"] = stats.tileSize;
  execution["halo"] = stats.contextHalo;
  execution["batch_size"] = stats.batchSize;
  execution["tiles_planned"] = stats.tilesPlanned;
  execution["tiles_processed"] = stats.tilesProcessed;
  if ( stats.batchReductions > 0 )
    execution["batch_reductions"] = stats.batchReductions;
  prov["execution"] = execution;

  // Detection semantics: the effective thresholds (request overrides applied)
  // and the vocabulary are part of the output identity — a run at conf 0.25
  // and a run at conf 0.5 are different products.
  const ModelDetectionContract &det = model.output.detection;
  Json::Value detectionJson( Json::objectValue );
  detectionJson["conf_threshold"] = det.confThreshold;
  detectionJson["nms_iou"] = det.nmsIou;
  if ( !det.layout.empty() )
    detectionJson["layout"] = det.layout;
  detectionJson["raw_detections"] = stats.rawDetections;
  detectionJson["detections_kept"] = stats.detectionsKept;
  Json::Value classesJson( Json::arrayValue );
  for ( const std::string &cls : det.classes )
    classesJson.append( cls );
  detectionJson["classes"] = classesJson;
  prov["detection"] = detectionJson;

  // Input grid — the same block the raster lanes record (Platform 8.0),
  // including the prepared-feed lineage (parity with buildProvenanceDocument).
  Json::Value inputs( Json::arrayValue );
  for ( const GridProvenance &grid : stats.inputGrids )
  {
    Json::Value input( Json::objectValue );
    input["name"] = grid.name;
    input["path"] = grid.path;
    if ( !grid.preparedFrom.empty() )
    {
      Json::Value prepared( Json::arrayValue );
      for ( const std::string &origin : grid.preparedFrom )
        prepared.append( origin );
      input["prepared_from"] = prepared;
    }
    if ( !grid.crs.empty() )
      input["crs"] = grid.crs;
    input["crs_verified"] = grid.crsVerified;
    input["width"] = grid.width;
    input["height"] = grid.height;
    if ( grid.frames > 1 )
      input["frames"] = grid.frames;
    if ( !grid.preprocessNote.empty() )
      input["preprocess"] = grid.preprocessNote;
    if ( grid.fingerprint.isObject() )
      input["fingerprint"] = grid.fingerprint;
    inputs.append( input );
  }
  prov["inputs"] = inputs;

  // A vector product: the output block describes features, not a grid — the
  // consumer-side verifier keys on format=="vector" and never GDALOpens it.
  Json::Value output( Json::objectValue );
  output["format"] = "vector";
  output["features"] = stats.detectionsKept;
  prov["output"] = output;

  prov["created_utc"] =
    QDateTime::currentDateTimeUtc().toString( Qt::ISODateWithMs ).toStdString();
  return prov;
}

} // namespace sicnu::operators::runtime
