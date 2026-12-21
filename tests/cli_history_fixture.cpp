// cli_history_fixture.cpp — seeds a REAL sicnu.run-record/1 store for the
// `history` CLI e2e (GOAL 04 WP-C). usage: cli_history_fixture <db-path>.
// Records exercise the contract the python driver asserts: newest-first
// order, millisecond-precision timestamps (governance #51), the sanitized
// parameter summary with a redacted credential, and all three surfaces.
#include "processing/framework/run_record_store.h"

#include <cstdio>
#include <string>

namespace
{

sicnu::run_history::RunRecord seed( const std::string &executionId,
                                    const std::string &algorithmId,
                                    const std::string &status,
                                    long long startedAtMs, long long finishedAtMs,
                                    sicnu::run_history::RunSurface surface,
                                    long long outputCount = 0 )
{
    sicnu::run_history::RunRecord record;
    record.executionId = executionId;
    record.algorithmId = algorithmId;
    record.status = status;
    record.startedAtMs = startedAtMs;
    record.finishedAtMs = finishedAtMs;
    record.surface = surface;
    record.outputCount = outputCount;
    record.paramSummary = {
        { "input", "string", "scene.tif" },
        { "api_key", "string", "[redacted]" },
    };
    record.logTail = "started\nfinished";
    return record;
}

} // namespace

int main( int argc, char **argv )
{
    if ( argc < 2 )
    {
        std::fprintf( stderr, "usage: cli_history_fixture <db-path>\n" );
        return 2;
    }
    sicnu::run_history::RunRecordStore store;
    if ( !store.open( argv[1] ) )
    {
        std::fprintf( stderr, "cannot open %s\n", argv[1] );
        return 3;
    }
    // Timestamps are fixed literals so the ms-precision assertion is stable.
    if ( store.append( seed( "task-10", "rs:ndvi", "completed", 1766220000000LL - 5000,
                             1766220000000LL, sicnu::run_history::RunSurface::Gui ) )
         == 0 )
        return 4;
    if ( store.append( seed( "task-20", "rs:pca", "failed", 1766220019787LL - 5000,
                             1766220019787LL, sicnu::run_history::RunSurface::Cli ) )
         == 0 )
        return 4;
    if ( store.append( seed( "task-30", "rs:kmeans", "completed", 1766220030000LL - 5000,
                             1766220030000LL, sicnu::run_history::RunSurface::Mcp, 2 ) )
         == 0 )
        return 4;
    std::printf( "cli_history_fixture: seeded 3 records into %s\n", argv[1] );
    return 0;
}
