// test_geospatial_swarm_p2_probe.cpp — regression case for the probe P2
// finding (issue #2162, goal-01 R8):
//   F-S-geospatial-07-03 — ProbeResult::toJson() emitted raw path and
//                     display_path: a credential-bearing URL reached tool and
//                     CLI output unredacted.
#include <catch2/catch_test_macros.hpp>

#include "geospatial/probe/probe.h"

TEST_CASE( "F-S-geospatial-07-03: probe JSON never leaks URL credentials",
           "[geospatial][swarm_p2][probe]" )
{
    sicnu::geo::ProbeResult result;
    result.path = "https://bob:s3cret@example.com/data/scene.tif";
    result.displayPath = "https://bob:s3cret@example.com/data/scene.tif";
    const auto json = result.toJson();
    const std::string serialized = json.toStyledString();
    INFO( serialized );
    // Master behavior (red): the password appears verbatim in the output.
    CHECK( serialized.find( "s3cret" ) == std::string::npos );
    // #776 redaction contract: the password is masked as *** while the
    // username stays readable (bob:***@) — the security invariant is the
    // secret's absence, not a literal placeholder spelling.
    CHECK( serialized.find( "bob:***@" ) != std::string::npos );

    // Credential-free and local paths stay untouched.
    sicnu::geo::ProbeResult plain;
    plain.path = "/data/local.tif";
    plain.displayPath = "/data/local.tif";
    const auto plainJson = plain.toJson();
    CHECK( plainJson["path"].asString() == "/data/local.tif" );
}
