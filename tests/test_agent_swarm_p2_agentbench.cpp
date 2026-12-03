// test_agent_swarm_p2_agentbench.cpp — regression case for the agentbench P2
// finding (issue #2163, goal-01 R2):
//   F-S-agent-agentbench-01-02 — pathInsideRoot() falls back to the raw
//                     prefix comparison for degenerate roots, so with the
//                     workspace root "." a path like "./../etc" normalizes to
//                     "../etc" yet still passes the "." prefix check and is
//                     accepted as inside the workspace.
#include <catch2/catch_test_macros.hpp>

#include "agentbench/trace.h"

using sicnu::agentbench::pathInsideRoot;

TEST_CASE( "F-S-agent-agentbench-01-02: a degenerate root cannot be escaped with dot-dot",
           "[agentbench][swarm_p2]" )
{
    // Master behavior (red): root "." normalizes to empty, the legacy raw
    // prefix compare runs, "./../etc" starts with "./" -> accepted as inside
    // the workspace. Fixed behavior: the RESOLVED form escapes the root.
    CHECK_FALSE( pathInsideRoot( "./../etc/passwd", "." ) );
    CHECK_FALSE( pathInsideRoot( "./..", "." ) );
    CHECK_FALSE( pathInsideRoot( "sub/../../escape", "." ) );

    // Contained paths under a degenerate root stay accepted (#1463 verdict
    // flip guard): anything that resolves without leaving the root. A bare
    // relative path ("data/…") was already rejected by the legacy raw-prefix
    // rule and stays so — the defect under fix is the dot-dot escape only.
    CHECK( pathInsideRoot( "./data/scene.tif", "." ) );

    // The meaningful-root guarantees from #1463 are unchanged.
    CHECK( pathInsideRoot( "/ws/data/scene.tif", "/ws" ) );
    CHECK( pathInsideRoot( "/ws/../etc/passwd", "/ws" ) == false );
    CHECK( pathInsideRoot( "/ws", "/ws" ) );
    CHECK( pathInsideRoot( "/w", "/ws" ) == false );
}
