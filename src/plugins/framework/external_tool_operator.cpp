/***************************************************************************
 * src/plugins/framework/external_tool_operator.cpp
 ***************************************************************************/
#include "external_tool_operator.h"

#include "operators/framework/rs_json_params.h"
#include "operators/framework/rs_operator_error.h"
#include "exprs/external_process.h"
#include "exprs/path_policy.h"

#include <filesystem>
#include <fstream>
#include "platform/portable.h"

namespace sicnu::plugins {

namespace {

std::string valueToString( const Json::Value &value )
{
    if ( value.isNull() )
        return {};
    if ( value.isString() )
        return value.asString();
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    return Json::writeString( builder, value );
}

/// Substitutes ${name} placeholders from params. Unknown placeholders are
/// an error (fail closed rather than passing raw shell-ish text through).
bool substitute( std::string text, const Json::Value &params,
                 const std::map<std::string, std::string> &overrides, std::string &out,
                 std::string &error )
{
    std::string result;
    size_t position = 0;
    while ( position < text.size() )
    {
        const size_t begin = text.find( "${", position );
        if ( begin == std::string::npos )
        {
            result += text.substr( position );
            break;
        }
        const size_t end = text.find( '}', begin );
        if ( end == std::string::npos )
        {
            error = "unterminated placeholder in '" + text + "'";
            return false;
        }
        result += text.substr( position, begin - position );
        const std::string name = text.substr( begin + 2, end - begin - 2 );

        auto overrideEntry = overrides.find( name );
        if ( overrideEntry != overrides.end() )
        {
            result += overrideEntry->second;
        }
        else if ( params.isMember( name ) )
        {
            result += valueToString( params[name] );
        }
        else
        {
            error = "placeholder ${" + name + "} has no matching parameter";
            return false;
        }
        position = end + 1;
    }
    out = result;
    return true;
}

void ensureParentDirectory( const std::string &path )
{
    // #1097: filesystem::path handles Windows backslashes; rfind('/') alone
    // left parents uncreated for Windows output paths and publish always failed.
    const std::filesystem::path parent = sicnu::portable::pathFromUtf8( path ).parent_path();
    if ( parent.empty() )
        return;
    std::error_code error;
    std::filesystem::create_directories( parent, error );
}

void removeFileNoThrow( const std::string &path )
{
    std::error_code error;
    std::filesystem::remove( sicnu::portable::pathFromUtf8( path ), error );
}

/// Temp outputs are children of the operator work directory. Any failed or
/// cancelled run must reap every one of them; publication releases the guard
/// only after all final outputs are in place.
class TempOutputCleanup
{
public:
    explicit TempOutputCleanup(
        const std::map<std::string, std::pair<std::string, std::string>> &moves )
        : mMoves( moves )
    {
    }
    TempOutputCleanup( const TempOutputCleanup & ) = delete;
    TempOutputCleanup &operator=( const TempOutputCleanup & ) = delete;
    ~TempOutputCleanup()
    {
        if ( !mActive )
            return;
        for ( const auto &entry : mMoves )
            removeFileNoThrow( entry.second.first );
    }
    void release() { mActive = false; }

private:
    const std::map<std::string, std::pair<std::string, std::string>> &mMoves;
    bool mActive = true;
};

} // namespace

ExternalToolOperator::ExternalToolOperator( std::string operatorId,
                                            exprs::ManifestOperator declaration,
                                            std::string pluginDir, bool spawnAllowed )
    : mOperatorId( std::move( operatorId ) )
    , mDeclaration( std::move( declaration ) )
    , mPluginDir( std::move( pluginDir ) )
    , mSpawnAllowed( spawnAllowed )
{
}

bool ExternalToolOperator::buildArgv( const Json::Value &params,
                                      sicnu::operators::RSOperatorContext &context,
                                      std::vector<std::string> &argv,
                                      std::map<std::string, std::pair<std::string, std::string>> &outputMoves,
                                      std::string &error ) const
{
    // Declared outputs are redirected to temp files and published (renamed)
    // only after a clean exit — the transactional publish contract.
    std::map<std::string, std::string> overrides;
    if ( !mPluginDir.empty() )
        overrides["plugin_dir"] = mPluginDir;
    for ( const exprs::ManifestPort &port : mDeclaration.outputs )
    {
        if ( outputMoves.count( port.name ) != 0 )
        {
            error = "duplicate output port '" + port.name + "' in the manifest declaration";
            return false;
        }
        const std::string finalPath =
            params.isMember( port.name ) ? valueToString( params[port.name] ) : std::string();
        if ( finalPath.empty() )
        {
            error = "output port '" + port.name + "' has no path parameter";
            return false;
        }
        std::string suffix;
        {
            // #1097: path::extension so Windows backslash paths still get a
            // suffix; rfind('.') + find('/') mis-detects e.g. C:\a.b\out.
            const auto ext = sicnu::portable::pathFromUtf8( finalPath ).extension().u8string();
            if ( !ext.empty() )
                suffix.assign( ext.begin(), ext.end() );
        }
        const std::string tempPath = context.tempPath( suffix );
        overrides[port.name] = tempPath;
        outputMoves[port.name] = { tempPath, finalPath };
    }

    for ( const std::string &raw : mDeclaration.external.argv )
    {
        std::string substituted;
        if ( !substitute( raw, params, overrides, substituted, error ) )
            return false;
        argv.push_back( substituted );
    }
    return true;
}

Json::Value ExternalToolOperator::run( const Json::Value &params,
                                       sicnu::operators::RSOperatorContext &context )
{
    context.throwIfCancelled();

    // Capability gate (plugin platform 9.0): the manifest's access object
    // explicitly declares externalProcess:false — refuse BEFORE anything
    // spawns. Typed PolicyRefused, not a generic failure.
    if ( !mSpawnAllowed )
    {
        throw sicnu::operators::RSOperatorError(
            sicnu::operators::ErrorCode::PolicyRefused,
            "manifest access declares externalProcess:false; operator '" + mOperatorId
                + "' may not spawn processes [E5005]" );
    }

    if ( !mDeclaration.hasExternalTool )
    {
        throw sicnu::operators::RSOperatorError(
            sicnu::operators::ErrorCode::NotInitialized, "operator has no external tool section" );
    }

    std::vector<std::string> argv;
    std::map<std::string, std::pair<std::string, std::string>> outputMoves;
    std::string error;
    if ( !buildArgv( params, context, argv, outputMoves, error ) )
    {
        throw sicnu::operators::RSOperatorError( sicnu::operators::ErrorCode::InvalidParameter,
                                                 std::move( error ) );
    }
    if ( argv.empty() || argv.front().empty() )
    {
        throw sicnu::operators::RSOperatorError(
            sicnu::operators::ErrorCode::InvalidParameter,
            "manifest external argv must contain a non-empty executable name" );
    }
    TempOutputCleanup tempOutputCleanup( outputMoves );

    exprs::ExternalProcessRequest request;
    request.argv = argv;
    request.environment = mDeclaration.external.environment;
    request.inheritEnvironment = mDeclaration.external.inheritEnvironment;
    request.timeoutSeconds = mDeclaration.external.timeoutSeconds;
    request.stdoutLimitBytes = mDeclaration.external.stdoutLimitBytes;
    request.stderrLimitBytes = mDeclaration.external.stderrLimitBytes;
    request.isCancelled = [&context]() { return context.isCancelled(); };
    // The plugin's own directory is a second containment root: external
    // tools legitimately read bundled payloads via ${plugin_dir} (#757).
    if ( !mPluginDir.empty() )
        request.additionalAllowedRoots.push_back( mPluginDir );
    // Declared outputs are redirected into the operator context's temp work
    // directory and later published to the final path — the child writes
    // there legitimately, so it is a containment root too (P1 review fix).
    request.additionalAllowedRoots.push_back( context.workDir() );
    if ( !mDeclaration.external.workingDirectoryParam.empty() )
    {
        // Accepts an absolute path or the name of a params key holding one.
        const std::string &spec = mDeclaration.external.workingDirectoryParam;
        std::string directory;
        if ( params.isMember( spec ) )
            directory = valueToString( params[spec] );
        else
            directory = spec;
        if ( !directory.empty() )
            request.workingDirectory = directory;
    }

    context.reportProgress( 0.05, "starting " + argv.front() );

    exprs::ExternalProcessResult processResult = exprs::ExternalProcess::run( request );

    if ( !processResult.stdErr.empty() )
        context.logInfo( processResult.stdErr.substr( 0, 2000 ) );

    if ( processResult.cancelled )
    {
        throw sicnu::operators::RSOperatorError( sicnu::operators::ErrorCode::Cancelled,
                                                 processResult.error );
    }
    if ( processResult.refusedByPolicy )
    {
        // Workspace effect policy refused the spawn before any process
        // existed (issue #757). Nothing ran, nothing was published.
        throw sicnu::operators::RSOperatorError( sicnu::operators::ErrorCode::ExternalProcessFailed,
                                                 processResult.error );
    }
    if ( processResult.timedOut )
    {
        throw sicnu::operators::RSOperatorError( sicnu::operators::ErrorCode::ExternalProcessTimeout,
                                                 processResult.error );
    }
    if ( !processResult.exitedCleanly() )
    {
        // Failed runs leave no partially-published outputs behind.
        std::string detail = "exit code " + std::to_string( processResult.exitCode );
        if ( processResult.exitSignal )
            detail += " (signal " + std::to_string( processResult.exitSignal ) + ")";
        if ( !processResult.started )
            detail = processResult.error;
        else if ( !processResult.stdErr.empty() )
            detail += ": " + processResult.stdErr.substr( 0, 1000 );
        throw sicnu::operators::RSOperatorError( sicnu::operators::ErrorCode::ExternalProcessFailed,
                                                 "external tool failed (" + detail + ")" );
    }

    // Transactional publish: validate EVERY declared output first, then move
    // them in manifest declaration order. std::map iteration is lexical and
    // used to make result["output"] depend on port names rather than the
    // manifest; outputMoves stays a map only because buildArgv's private
    // signature predates this contract.
    struct PublishMove
    {
        std::string port;
        std::string tempPath;
        std::string finalPath;
        std::string backupPath;
        bool backupHeld = false;
        bool finalPublished = false;
    };
    std::vector<PublishMove> pending;
    pending.reserve( mDeclaration.outputs.size() );
    for ( const exprs::ManifestPort &port : mDeclaration.outputs )
    {
        const auto moveIt = outputMoves.find( port.name );
        if ( moveIt == outputMoves.end() )
        {
            throw sicnu::operators::RSOperatorError(
                sicnu::operators::ErrorCode::InvalidParameter,
                "internal output publication state is missing port '" + port.name + "'" );
        }
        PublishMove move;
        move.port = port.name;
        move.tempPath = moveIt->second.first;
        move.finalPath = moveIt->second.second;

        std::error_code tempError;
        const bool tempExists = std::filesystem::exists(
            sicnu::portable::pathFromUtf8( move.tempPath ), tempError );
        if ( tempError || !tempExists )
        {
            throw sicnu::operators::RSOperatorError(
                sicnu::operators::ErrorCode::FileNotWritable,
                "external tool did not produce declared output '" + move.port + "'" );
        }
        if ( !exprs::PathPolicy::workspaceRoot().empty() )
        {
            bool contained = exprs::PathPolicy::resolvesInsideRoot(
                exprs::PathPolicy::workspaceRoot(), move.finalPath );
            if ( !contained && !mPluginDir.empty() )
                contained = exprs::PathPolicy::resolvesInsideRoot( mPluginDir, move.finalPath );
            if ( !contained )
            {
                throw sicnu::operators::RSOperatorError(
                    sicnu::operators::ErrorCode::FileNotWritable,
                    "output path escapes the workspace policy: " + move.finalPath );
            }
        }
        std::error_code finalError;
        const bool finalExists = std::filesystem::exists(
            sicnu::portable::pathFromUtf8( move.finalPath ), finalError );
        if ( finalError )
        {
            throw sicnu::operators::RSOperatorError(
                sicnu::operators::ErrorCode::FileNotWritable,
                "cannot inspect output target '" + move.finalPath + "': " + finalError.message() );
        }
        if ( finalExists )
        {
            const auto tempNameU8 =
                sicnu::portable::pathFromUtf8( move.tempPath ).filename().u8string();
            std::string tempName( tempNameU8.begin(), tempNameU8.end() );
            if ( tempName.empty() )
                tempName = "output";
            move.backupPath = move.finalPath + ".sicnu-publish-" + tempName + ".bak";
            std::error_code backupExistsError;
            if ( std::filesystem::exists( sicnu::portable::pathFromUtf8( move.backupPath ),
                                          backupExistsError ) )
            {
                throw sicnu::operators::RSOperatorError(
                    sicnu::operators::ErrorCode::FileNotWritable,
                    "publish backup path already exists: " + move.backupPath );
            }
        }
        ensureParentDirectory( move.finalPath );
        pending.push_back( std::move( move ) );
    }

    auto rollbackPublished = [&pending]() {
        for ( auto it = pending.rbegin(); it != pending.rend(); ++it )
        {
            if ( it->finalPublished )
                removeFileNoThrow( it->finalPath );
            if ( it->backupHeld )
            {
                std::error_code restoreError;
                std::filesystem::rename( sicnu::portable::pathFromUtf8( it->backupPath ),
                                         sicnu::portable::pathFromUtf8( it->finalPath ),
                                         restoreError );
            }
        }
    };

    Json::Value published( Json::objectValue );
    for ( auto &move : pending )
    {
        if ( !move.backupPath.empty() )
        {
            std::error_code backupError;
            std::filesystem::rename( sicnu::portable::pathFromUtf8( move.finalPath ),
                                     sicnu::portable::pathFromUtf8( move.backupPath ),
                                     backupError );
            if ( backupError )
            {
                rollbackPublished();
                throw sicnu::operators::RSOperatorError(
                    sicnu::operators::ErrorCode::FileNotWritable,
                    "cannot stage existing output '" + move.finalPath + "': "
                        + backupError.message() );
            }
            move.backupHeld = true;
        }

        // Copy+remove instead of rename when crossing filesystems.
        std::error_code renameError;
        std::filesystem::rename( sicnu::portable::pathFromUtf8( move.tempPath ),
                                 sicnu::portable::pathFromUtf8( move.finalPath ), renameError );
        if ( renameError )
        {
            std::error_code copyError;
            std::filesystem::copy_file( sicnu::portable::pathFromUtf8( move.tempPath ),
                                        sicnu::portable::pathFromUtf8( move.finalPath ),
                                        std::filesystem::copy_options::overwrite_existing,
                                        copyError );
            if ( copyError )
            {
                // A failed copy can leave a partial target. Remove only that
                // partial file, then restore backups/deletes for outputs
                // already published in this transaction.
                removeFileNoThrow( move.finalPath );
                rollbackPublished();
                throw sicnu::operators::RSOperatorError(
                    sicnu::operators::ErrorCode::FileNotWritable,
                    "cannot publish output '" + move.finalPath + "': " + copyError.message() );
            }
            std::error_code removeError;
            std::filesystem::remove( sicnu::portable::pathFromUtf8( move.tempPath ), removeError );
            if ( removeError )
            {
                // The publication itself succeeded. A stale temp copy is a
                // cleanup warning, not a false failure of the operator.
                context.logInfo( "warning: published output '" + move.finalPath
                                 + "' but could not remove temporary copy: "
                                 + removeError.message() );
            }
        }
        move.finalPublished = true;
        published[move.port] = move.finalPath;
    }

    // All outputs are in place. Overwritten predecessors may now be dropped;
    // until this point they were retained so a mid-transaction failure could
    // restore them.
    for ( const auto &move : pending )
    {
        if ( move.backupHeld )
            removeFileNoThrow( move.backupPath );
    }
    tempOutputCleanup.release();

    context.reportProgress( 1.0, "completed" );

    Json::Value result( Json::objectValue );
    result["success"] = true;
    result["operator"] = mOperatorId;
    result["exit_code"] = processResult.exitCode;
    for ( const std::string &key : published.getMemberNames() )
        result[key] = published[key];
    if ( !pending.empty() )
        result["output"] = published[pending.front().port];
    if ( published.empty() && !processResult.stdOut.empty() )
    {
        // Pure-manifest tools report through stdout; surface it (bounded).
        result["stdout"] = processResult.stdOut.substr( 0, 65536 );
    }
    if ( processResult.truncatedStdout )
        result["stdout_truncated"] = true;
    if ( processResult.truncatedStderr )
        result["stderr_truncated"] = true;
    // MSVC's long is 32-bit — jsoncpp has no matching operator=; the Int64
    // cast is exact on Linux (long == 64-bit) and lossless here too.
    result["duration_ms"] = static_cast<Json::Int64>( processResult.durationMs );
    return result;
}

} // namespace sicnu::plugins
