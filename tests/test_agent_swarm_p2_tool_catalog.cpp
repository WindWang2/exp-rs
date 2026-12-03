// test_agent_swarm_p2_tool_catalog.cpp — regression case for the agent
// tool-catalog P2 finding (issue #2163, goal-01 R2):
//   F-S-agent-tool-catalog-01-01 — the sensitive-assignment rule's value
//                     character class stops at the first "@", "!" or "#"…
//                     so `password=P@ssw0rd!` masks only "P" and leaks
//                     "@ssw0rd!" into MCP/CLI output. The header contract
//                     says a false positive is tolerated, a false negative
//                     is not — the value class must swallow these bytes.
#include <catch2/catch_test_macros.hpp>

#include "agent/tool_catalog/surface_redaction.h"

#include <string>

using sicnu::agent::tool_catalog::redaction::redact;

TEST_CASE( "F-S-agent-tool-catalog-01-01: secret values survive @ ! # without leaking",
           "[agent][swarm_p2][tool_catalog]" )
{
    // Master behavior (red): the value match ends at '@' — the redacted
    // form still carries the rest of the secret verbatim.
    CHECK( redact( QStringLiteral( "password=P@ssw0rd!" ) ).toStdString()
           == "password=[REDACTED]" );
    CHECK( redact( QStringLiteral( "api_key=abcd#1234" ) ).toStdString()
           == "api_key=[REDACTED]" );
    CHECK( redact( QStringLiteral( "secret-token=hunter2!extra" ) ).toStdString()
           == "secret-token=[REDACTED]" );
    CHECK( redact( QStringLiteral( "token: value.with@at#hash" ) ).toStdString()
           == "token: [REDACTED]" );

    // The non-secret shapes the rules protect stay intact (no over-redaction
    // regressions from widening the class). The URL rule runs first and owns
    // scheme://user:password@host shapes end to end.
    CHECK( redact( QStringLiteral( "postgres://bob:s3cret@db.example.com/x" ) ).toStdString()
           == "[REDACTED-URL]@db.example.com/x" );
    CHECK( redact( QStringLiteral( "user@host is not a secret" ) ).toStdString()
           == "user@host is not a secret" );
    CHECK( redact( QStringLiteral( "password=\"plain\" remains quoted-aware" ) ).toStdString()
           .find( "[REDACTED]" ) != std::string::npos );
}
