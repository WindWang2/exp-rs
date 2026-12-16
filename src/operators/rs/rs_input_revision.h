#pragma once

#include "operators/framework/rs_operator_error.h"
#include "platform/portable.h"

#include <qgsdatasourceresolver.h>

#include <QString>

#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>

#if !defined( _WIN32 )
#include <sys/stat.h>
#endif

namespace sicnu::operators::rs
{

/// Adds a conservative local-file revision token for a chunked run identity.
/// Remote/non-local inputs cannot certify persistent tile reuse; callers use
/// @a reusableIdentity to downgrade or refuse resumable execution.
inline void fingerprintInputRevisionForRunIdentity( const std::string &prefix,
                                                    const std::string &path,
                                                    Json::Value &into,
                                                    bool &reusableIdentity )
{
    const QString source = QString::fromStdString( path );
    if ( !QgsDataSourceResolver::requiresLocalExistenceCheck( source ) )
    {
        reusableIdentity = false;
        return;
    }
    const std::filesystem::path p =
        sicnu::portable::pathFromUtf8( QgsDataSourceResolver::localPath( source ).toStdString() );
    std::error_code statEc;
    const std::uintmax_t bytes = std::filesystem::file_size( p, statEc );
    if ( statEc )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "Input raster cannot be fingerprinted for run identity: " + path +
                                   " (" + statEc.message() + ")" );
    const std::intmax_t mtime =
        static_cast<std::intmax_t>( std::filesystem::last_write_time( p, statEc )
                                        .time_since_epoch()
                                        .count() );
    if ( statEc )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "Input raster timestamp cannot be read for run identity: " + path +
                                   " (" + statEc.message() + ")" );
#if defined( _WIN32 )
    const std::intmax_t inodeChange = mtime;
#else
    struct stat st {};
    if ( ::stat( p.c_str(), &st ) != 0 )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "Input raster status cannot be read for run identity: " + path );
    const std::intmax_t inodeChange = static_cast<std::intmax_t>( st.st_ctime );
#endif
    into[prefix + "Bytes"] = Json::UInt64( bytes );
    into[prefix + "Mtime"] = Json::Int64( mtime );
    into[prefix + "Ictime"] = Json::Int64( inodeChange );
}

} // namespace sicnu::operators::rs
