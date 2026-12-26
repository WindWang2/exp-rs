// test_fault_injection.cpp — Phase M chaos matrix (FAILURE_MATRIX.md rows not
// already covered by the phase suites): cache corruption self-heal, checkpoint
// corruption skip, ghost-checkpoint double-execution election, run-history
// archive bounds, and cross-process run-lock double ownership. Every fault
// must end in a predictable, recoverable state — never silent wrong data.
#include "platform/portable.h"
#include <catch2/catch_test_macros.hpp>

#include "data/artifact_object_pool.h"
#include "data/execution_fingerprint.h"
#include "workflow/workflow_checkpoint.h"
#include "workflow/workflow_run_lock.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>

#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#ifdef _WIN32
#include <windows.h>
#endif

using namespace sicnu::data;
using namespace sicnu::workflow;

namespace
{
void writeBytes( const QString &path, const QByteArray &bytes )
{
    QFile f( path );
    REQUIRE( f.open( QIODevice::WriteOnly ) );
    f.write( bytes );
    f.close();
}

std::string selfExePath()
{
#if defined( _WIN32 )
    // Wide API + UTF-8 conversion: callers pass this to QString::fromStdString
    // (UTF-8); GetModuleFileNameA returned ACP bytes which broke Chinese paths.
    for ( DWORD capacity = MAX_PATH; capacity <= 32768; capacity *= 2 )
    {
        std::vector<wchar_t> buffer( capacity, L'\0' );
        const DWORD size = ::GetModuleFileNameW( nullptr, buffer.data(), capacity );
        if ( size == 0 )
            break;
        if ( size < capacity )
            return sicnu::portable::utf8FromWide( std::wstring( buffer.data(), size ) );
    }
    return {};
#elif defined( __APPLE__ )
    std::vector<char> buffer( 4096 );
    uint32_t size = static_cast<uint32_t>( buffer.size() );
    if ( _NSGetExecutablePath( buffer.data(), &size ) == 0 )
        return std::string( buffer.data() );
    return {};
#else
    std::error_code ec;
    if ( const auto path = std::filesystem::read_symlink( "/proc/self/exe", ec ); !ec )
        return path.generic_string();
    return {};
#endif
}

struct PooledExecutionFixture
{
    QTemporaryDir dir;
    ArtifactObjectPool pool;
    QString payload;

    PooledExecutionFixture()
    {
        payload = dir.filePath( "payload.tif" );
        writeBytes( payload, "cacheable-bytes" );
        QString err;
        REQUIRE( pool.enable( dir.filePath( "pool" ), &err ) );
    }
};
} // namespace

TEST_CASE( "corrupted pool object self-heals into a miss, never a wrong serve",
           "[fault][cache_corruption]" )
{
    PooledExecutionFixture fx;

    sicnu::data::PoolExecution execution;
    execution.declaredOriginal = fx.payload;
    auto object = fx.pool.put( fx.payload, true );
    REQUIRE( object );
    execution.objects.append( *object );
    execution.payloadJson = "{\"output\":\"/x.tif\"}";
    REQUIRE( fx.pool.recordExecution( "fp-corrupt-1", execution ) );

    // Healthy lookup serves.
    const auto healthy = fx.pool.lookupExecution( "fp-corrupt-1" );
    REQUIRE( healthy );
    REQUIRE( healthy->objects.size() == 1 );

    // Corrupt the pooled bytes (bit rot / external write).
    QFile objectFile( object->poolPath );
    REQUIRE( objectFile.open( QIODevice::ReadWrite ) );
    objectFile.seek( 0 );
    objectFile.write( "CORRUPTED-CORRUPT" );
    objectFile.close();

    // The next lookup refuses to serve: digest mismatch → nullopt → a real
    // execution re-runs. Silent wrong data is impossible through this path.
    REQUIRE_FALSE( fx.pool.lookupExecution( "fp-corrupt-1" ) );
}

TEST_CASE( "a truncated cache file is not pooled as valid content", "[fault][partial_copy]" )
{
    PooledExecutionFixture fx;
    // Simulate a partial copy: the source shrinks between digest and staging
    // is not directly injectable, so verify the staged-copy contract instead:
    // an object file rewritten to a different size is rejected by lookup.
    auto object = fx.pool.put( fx.payload, true );
    REQUIRE( object );
    REQUIRE( object->size == QByteArray( "cacheable-bytes" ).size() );
    sicnu::data::PoolExecution execution;
    execution.declaredOriginal = fx.payload;
    execution.objects.append( *object );
    execution.payloadJson = "{\"output\":\"/truncated.tif\"}";
    REQUIRE( fx.pool.recordExecution( "fp-truncated", execution ) );
    REQUIRE( fx.pool.lookupExecution( "fp-truncated" ) );
    QFile::remove( object->poolPath );
    writeBytes( object->poolPath, "short" );
    REQUIRE_FALSE( fx.pool.lookupExecution( "fp-truncated" ) );
}

TEST_CASE( "eviction never deletes a shared content-addressed object",
           "[fault][cas_eviction][issue758]" )
{
    PooledExecutionFixture fx;
    fx.pool.setEvictionGraceMs( 0 );

    // Two executions produced byte-identical output: ONE object, TWO records.
    sicnu::data::PoolExecution first, second;
    first.declaredOriginal = second.declaredOriginal = fx.payload;
    auto firstObject = fx.pool.put( fx.payload, true );
    REQUIRE( firstObject );
    first.objects.append( *firstObject );
    first.payloadJson = "{\"output\":\"/a.tif\"}";
    REQUIRE( fx.pool.recordExecution( "fp-shared-a", first ) );

    auto secondObject = fx.pool.put( fx.payload, true );
    REQUIRE( secondObject );
    REQUIRE( secondObject->poolPath == firstObject->poolPath );  // dedup hit
    second.objects.append( *secondObject );
    second.payloadJson = "{\"output\":\"/b.tif\"}";
    REQUIRE( fx.pool.recordExecution( "fp-shared-b", second ) );

    // Evict execution A while B stays live.
    REQUIRE( fx.pool.forgetExecution( "fp-shared-a" ) );
    fx.pool.evictToBytes( 0 );

    // B must still resolve: the shared object survives (a deleted shared
    // object would silently defeat the persistent tier exactly when content
    // dedups — issue #758-5).
    const auto served = fx.pool.lookupExecution( "fp-shared-b" );
    REQUIRE( served );
    REQUIRE( served->objects.size() == 1 );
    REQUIRE( QFile::exists( served->objects.first().poolPath ) );
}

TEST_CASE( "a corrupt checkpoint is skipped, not fatal", "[fault][checkpoint_corruption]" )
{
    QTemporaryDir dir;
    const QString good = dir.filePath( "checkpoint_run-good.json" );
    writeBytes( good, "{\"valid\":true}" ); // invalid run JSON on purpose

    const auto runs = WorkflowCheckpointManager().recoverInterruptedRuns( dir.path() );
    // Neither crashes nor resurrects data: zero recovered runs.
    REQUIRE( runs.empty() );
    // The corrupt file is left in place (skipped, not destroyed).
    REQUIRE( QFile::exists( good ) );
}

TEST_CASE( "ghost checkpoint election prevents double execution",
           "[fault][ghost_checkpoint]" )
{
    QTemporaryDir dir;
    // Simulate the crash window: an Interrupted original checkpoint and a
    // newer post-resume ghost for the SAME run id.
    const QString original = dir.filePath( "checkpoint_run-1.json" );
    const QString ghost = dir.filePath( "checkpoint_run-1_resume.json" );
    writeBytes( original, "{}" );
    QFile( ghost ).close();
    REQUIRE( QFile( ghost ).open( QIODevice::WriteOnly ) );
    QFile( ghost ).write( "{}" );
    QFile( ghost ).close();
    // Make the ghost provably newer (explicit timestamp; mtime granularity on
    // some filesystems makes write-order nondeterministic).
    QFile ghostFile( ghost );
    REQUIRE( ghostFile.open( QIODevice::ReadWrite ) );
    REQUIRE( ghostFile.setFileTime( QDateTime::currentDateTimeUtc().addSecs( 5 ),
                                    QFileDevice::FileModificationTime ) );
    ghostFile.close();

    const int quarantined = WorkflowCheckpointManager::electCheckpoints( dir.path() );
    REQUIRE( quarantined == 1 );
    // Exactly one of the two remains listed; the other is renamed (not lost).
    const int remaining = QDir( dir.path() )
                              .entryList( QStringList{ QStringLiteral( "checkpoint_run-1*.json" ) } )
                              .size();
    REQUIRE( remaining == 1 );
    const int orphaned =
        QDir( dir.path() ).entryList( QStringList{ QStringLiteral( "*.orphaned" ) } ).size();
    REQUIRE( orphaned == 1 );
}

TEST_CASE( "completed run checkpoints archive with a bounded history",
           "[fault][history]" )
{
    QTemporaryDir dir;
    for ( int i = 0; i < 55; ++i )
    {
        const QString cp = dir.filePath( QStringLiteral( "checkpoint_hist-%1.json" ).arg( i ) );
        writeBytes( cp, "{}" );
        // Distinct mtimes so the pruning order is deterministic.
        REQUIRE( WorkflowCheckpointManager::archiveCompletedRun( cp, dir.path(), 50 ) );
    }
    const auto history =
        QDir( dir.filePath( "history" ) )
            .entryList( QStringList{ QStringLiteral( "checkpoint_*.json" ) }, QDir::Files );
    REQUIRE( history.size() == 50 );
    // Completed checkpoint is no longer in the live directory.
    REQUIRE_FALSE( QFile::exists( dir.filePath( "checkpoint_hist-0.json" ) ) );
}


TEST_CASE( "fault lock child contender", "[.fault-lock-child]" )
{
    // Hidden child process for the double-start case. It runs in a fresh
    // process image (never a forked copy of this binary's Qt/runtime state).
    const QString lockPath = qEnvironmentVariable( "SICNU_FAULT_LOCK_PATH" );
    REQUIRE( !lockPath.isEmpty() );
    WorkflowRunLock second( lockPath );
    REQUIRE( second.tryAcquire() == WorkflowRunLock::TryResult::HeldByLiveOwner );
}

TEST_CASE( "a second process cannot own an actively locked run", "[fault][double_start]" )
{
    QTemporaryDir dir;
    const QString lockPath =
        WorkflowRunLock::lockPathForRun( dir.path(), std::string( "run-double" ) );
    WorkflowRunLock first( lockPath );
    const auto acquired = first.tryAcquire();
    REQUIRE( acquired == WorkflowRunLock::TryResult::Acquired );

    const std::string executable = selfExePath();
    REQUIRE( !executable.empty() );
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert( QStringLiteral( "SICNU_FAULT_LOCK_PATH" ), lockPath );
    QProcess child;
    child.setProcessEnvironment( environment );
    child.setProcessChannelMode( QProcess::MergedChannels );
    child.start( QString::fromStdString( executable ),
                 { QStringLiteral( "fault lock child contender" ) } );
    REQUIRE( child.waitForStarted( 10000 ) );
    REQUIRE( child.waitForFinished( 30000 ) );
    INFO( child.readAll().toStdString() );
    REQUIRE( child.exitStatus() == QProcess::NormalExit );
    REQUIRE( child.exitCode() == 0 );
}

TEST_CASE( "repeated identical workflow submissions serialize via the run lock",
           "[fault][concurrent_identical]" )
{
    // The flock contract (kernel-owned, released on death) is what makes a
    // killed owner safe: after the lock object dies, the next acquirer wins.
    QTemporaryDir dir;
    const QString lockPath =
        WorkflowRunLock::lockPathForRun( dir.path(), std::string( "run-reuse" ) );
    {
        WorkflowRunLock owner( lockPath );
        REQUIRE( owner.tryAcquire() == WorkflowRunLock::TryResult::Acquired );
    } // "process death": descriptor closed
    WorkflowRunLock next( lockPath );
    REQUIRE( next.tryAcquire() == WorkflowRunLock::TryResult::Acquired );
}

// R20-02: put() must self-heal a torn object under a content address — a
// crash between rename and durability, or external bit rot, otherwise
// poisons that digest FOREVER (every re-put hits the mismatch branch and
// returns nullopt, and nothing evicts an unreferenced object).
TEST_CASE( "put() re-stages a corrupted object instead of permanently refusing the digest",
           "[fault][cache_corruption][reput]" )
{
    PooledExecutionFixture fx;

    auto first = fx.pool.put( fx.payload, true );
    REQUIRE( first );

    // Tear the stored bytes (simulates a crash between publish and
    // durability, or external corruption).
    {
        QFile torn( first->poolPath );
        REQUIRE( torn.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
        torn.write( "TORN" );
        torn.close();
    }

    // RED on master: the existing-object branch sees digest != expected and
    // returns nullopt — the digest is poisoned until manual intervention.
    auto second = fx.pool.put( fx.payload, true );
    REQUIRE( second );
    CHECK( second->digest == first->digest );
    CHECK( second->poolPath == first->poolPath );
    CHECK( second->size == QByteArray( "cacheable-bytes" ).size() );

    // The healed object really carries the payload bytes again.
    QFile healed( second->poolPath );
    REQUIRE( healed.open( QIODevice::ReadOnly ) );
    CHECK( healed.readAll() == QByteArray( "cacheable-bytes" ) );
    healed.close();
}
