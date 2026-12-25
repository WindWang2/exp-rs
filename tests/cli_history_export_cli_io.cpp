// tests/cli_history_export_cli_io.cpp — CliIO mirror TU for the
// cli_history_export_fixture (GOAL 05 WP B).
//
// The `history` dispatch branch lives in cli_commands.cpp, which is held by
// an open PR (GOAL header rule: read-only). The fixture therefore compiles
// history_commands.cpp — whose commands emit through CliIO::finish — plus
// this TU, which mirrors the THREE CliIO member functions and nothing else
// from cli_commands.cpp (finish / reportProgress / reportLog;
// extractGlobalFlags is inline in cli_commands.h).
//
// The mirror is pinned by test_run_record_export.cpp's drift guard: the
// bodies below must stay byte-identical (modulo whitespace) to the ones in
// src/cli/cli_commands.cpp. If that file ever changes CliIO::finish, the
// guard fails and this TU must be updated in the same commit.
#include "cli/cli_commands.h"

#include <sdk/exprs/version.h>

#include <iostream>

namespace sicnu::cli {

void CliIO::reportProgress( int stepIndex, int totalSteps, double stepProgress,
                            const std::string &message ) const
{
    if ( quiet )
        return;
    const int percent = static_cast<int>( stepProgress * 100.0 );
    if ( progressJson || json || jsonLines )
    {
        Json::Value record( Json::objectValue );
        record["type"] = "progress";
        record["step"] = stepIndex;
        record["steps"] = totalSteps;
        record["percent"] = percent;
        record["message"] = message;
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        std::cerr << Json::writeString( builder, record ) << "\n";
        return;
    }
    std::cerr << "[Step " << stepIndex << "/" << totalSteps << " " << percent << "%] " << message
              << "\n";
}

void CliIO::reportLog( const std::string &level, const std::string &message ) const
{
    if ( quiet )
        return;
    if ( json || jsonLines || progressJson )
    {
        Json::Value record( Json::objectValue );
        record["type"] = "log";
        record["level"] = level;
        record["message"] = message;
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        std::cerr << Json::writeString( builder, record ) << "\n";
        return;
    }
    std::cerr << "[" << level << "] " << message << "\n";
}

int CliIO::finish( bool ok, const std::string &command, Json::Value data, int exitCode,
                   const Json::Value &diagnostics, const std::string &errorMessage,
                   const CliErrorDetails *errorDetails ) const
{
    if ( json || jsonLines )
    {
        Json::Value envelope( Json::objectValue );
        envelope["ok"] = ok;
        envelope["command"] = command;
        if ( !errorMessage.empty() )
            envelope["error"] = errorMessage;
        envelope["data"] = data;
        if ( !diagnostics.isNull() )
            envelope["diagnostics"] = diagnostics;
        if ( errorDetails )
            envelope["error_details"] = errorDetails->toJson();
        envelope["api_version"] = std::string( EXP_RS_PLUGIN_API_VERSION );
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        std::cout << Json::writeString( builder, envelope ) << "\n";
    }
    else if ( !ok && !errorMessage.empty() )
    {
        if ( !errorDetails )
        {
            std::cerr << errorMessage << "\n";
        }
        else
        {
            // One structured stderr line: code + reason + optional
            // expected/actual/hint segments (the four-tuple).
            std::string line = "[" + errorDetails->codeToken() + "] " + errorMessage;
            if ( !errorDetails->expected.empty() )
                line += "; expected: " + errorDetails->expected;
            if ( !errorDetails->actual.empty() )
                line += "; actual: " + errorDetails->actual;
            if ( !errorDetails->hint.empty() )
                line += "; hint: " + errorDetails->hint;
            std::cerr << line << "\n";
        }
    }
    return exitCode;
}

} // namespace sicnu::cli
