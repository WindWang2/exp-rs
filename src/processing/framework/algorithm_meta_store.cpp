// src/processing/framework/algorithm_meta_store.cpp
#include <algorithm>
#include "algorithm_meta_store.h"

#include "operators/framework/runtime_paths.h"
#include "geospatial/util/atomic_fs.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cstdint>
#include <fstream>
#include <mutex>
#include <system_error>

namespace sicnu::processing {

namespace {

std::mutex &storeMutex()
{
  static std::mutex mutex;
  return mutex;
}

/// FNV-1a over the full id: deterministic, stable across runs/platforms and
/// used only to disambiguate a canonical-filename collision.
std::string idSuffix( const std::string &id )
{
  std::uint64_t hash = 1469598103934665603ULL;
  for ( const unsigned char c : id )
  {
    hash ^= c;
    hash *= 1099511628211ULL;
  }
  static const char digits[] = "0123456789abcdef";
  std::string hex( 16, '0' );
  for ( int i = 15; i >= 0; --i )
  {
    hex[static_cast<std::size_t>( i )] = digits[hash & 0xF];
    hash >>= 4;
  }
  return hex;
}

} // namespace

Json::Value AlgorithmMetaEntry::toJson() const
{
  Json::Value out( Json::objectValue );
  out["id"] = id;
  out["task"] = task;
  out["input"] = input;
  out["output"] = output;
  if ( gpuDeclared )
    out["gpu"] = gpu;
  if ( accuracy >= 0.0 )
    out["accuracy"] = accuracy;
  if ( !notes.empty() )
    out["notes"] = notes;
  if ( !tags.empty() )
  {
    Json::Value tagArray( Json::arrayValue );
    for ( const auto &tag : tags )
      tagArray.append( tag );
    out["tags"] = tagArray;
  }
  return out;
}

AlgorithmMetaStore &AlgorithmMetaStore::instance()
{
  static AlgorithmMetaStore store;
  return store;
}

size_t AlgorithmMetaStore::loadFromDirectory( const std::string &dir )
{
  std::lock_guard<std::mutex> lock( storeMutex() );
  mEntries.clear();

  const QDir sidecarDir( QString::fromStdString( dir ) );
  if ( !sidecarDir.exists() )
    return 0;

  const auto files = sidecarDir.entryInfoList( { QStringLiteral( "*.json" ) }, QDir::Files, QDir::Name );
  for ( const auto &file : files )
  {
    QFile handle( file.absoluteFilePath() );
    if ( !handle.open( QIODevice::ReadOnly ) )
      continue;

    const QJsonDocument doc = QJsonDocument::fromJson( handle.readAll() );
    if ( !doc.isObject() )
      continue;

    const QJsonObject obj = doc.object();
    AlgorithmMetaEntry entry;
    entry.id = obj.value( QStringLiteral( "id" ) ).toString().toStdString();
    if ( entry.id.empty() )
      continue;
    entry.task = obj.value( QStringLiteral( "task" ) ).toString().toStdString();
    entry.input = obj.value( QStringLiteral( "input" ) ).toString().toStdString();
    entry.output = obj.value( QStringLiteral( "output" ) ).toString().toStdString();
    if ( obj.contains( QStringLiteral( "gpu" ) ) )
    {
      entry.gpu = obj.value( QStringLiteral( "gpu" ) ).toBool( false );
      entry.gpuDeclared = true;
    }
    const QJsonValue accuracy = obj.value( QStringLiteral( "accuracy" ) );
    entry.accuracy = accuracy.isDouble() ? accuracy.toDouble() : -1.0;
    entry.notes = obj.value( QStringLiteral( "notes" ) ).toString().toStdString();
    for ( const auto &tag : obj.value( QStringLiteral( "tags" ) ).toArray() )
      entry.tags.push_back( tag.toString().toStdString() );

    mEntries.emplace( entry.id, std::move( entry ) );
  }
  return mEntries.size();
}

size_t AlgorithmMetaStore::loadDefaults()
{
  return loadFromDirectory(
    resolveRuntimeDataPath( QStringLiteral( "data/processing/algorithm_meta" ) ).toStdString() );
}

std::optional<AlgorithmMetaEntry> AlgorithmMetaStore::find( const std::string &id ) const
{
  std::lock_guard<std::mutex> lock( storeMutex() );
  const auto it = mEntries.find( id );
  if ( it == mEntries.end() )
    return std::nullopt;
  return it->second;
}

std::vector<AlgorithmMetaEntry> AlgorithmMetaStore::entries() const
{
  std::lock_guard<std::mutex> lock( storeMutex() );
  std::vector<AlgorithmMetaEntry> result;
  result.reserve( mEntries.size() );
  for ( const auto &[id, entry] : mEntries )
    result.push_back( entry );
  return result;
}

size_t AlgorithmMetaStore::size() const
{
  std::lock_guard<std::mutex> lock( storeMutex() );
  return mEntries.size();
}



std::optional<AlgorithmMetaEntry> AlgorithmMetaStore::resolveAgainstDescriptor(
    const std::string &id,
    const AgentMetadata &descriptor,
    std::vector<std::string> *drift ) const
{
    auto entry = find( id );
    if ( !entry )
        return std::nullopt;

    auto noteDrift = [drift]( const char *field, const std::string &sidecarValue,
                              const std::string &descriptorValue ) {
        if ( drift )
            drift->push_back( std::string( field ) + ": sidecar=" + sidecarValue
                              + " descriptor=" + descriptorValue + " (descriptor wins)" );
    };

    if ( !descriptor.taskFamily.empty() )
    {
        if ( entry->task != descriptor.taskFamily )
        {
            noteDrift( "task", entry->task.empty() ? "<unset>" : entry->task,
                       descriptor.taskFamily );
            entry->task = descriptor.taskFamily;
        }
    }
    {
        // gpu: authoritative ONLY when the descriptor explicitly declared the
        // capability (tri-state); an undeclared descriptor must not flip an
        // honest sidecar gpu:true to false (review P2).
        if ( descriptor.gpuDeclared && entry->gpu != descriptor.gpuAccelerated )
        {
            noteDrift( "gpu", entry->gpu ? "true" : "false",
                       descriptor.gpuAccelerated ? "true" : "false" );
            entry->gpu = descriptor.gpuAccelerated;
        }
    }
    if ( descriptor.accuracy >= 0.0 && entry->accuracy != descriptor.accuracy )
    {
        if ( entry->accuracy >= 0.0 )
            noteDrift( "accuracy", std::to_string( entry->accuracy ),
                       std::to_string( descriptor.accuracy ) );
        entry->accuracy = descriptor.accuracy;
    }
    if ( !descriptor.notes.empty() && entry->notes != descriptor.notes )
    {
        if ( !entry->notes.empty() )
            noteDrift( "notes", "<sidecar text>", "<descriptor text>" );
        entry->notes = descriptor.notes;
    }
    if ( !descriptor.tags.empty() )
    {
        // Union merge, descriptor order first, duplicates dropped.
        std::vector<std::string> merged = descriptor.tags;
        for ( const auto &t : entry->tags )
        {
            if ( std::find( merged.begin(), merged.end(), t ) == merged.end() )
                merged.push_back( t );
        }
        entry->tags = std::move( merged );
    }
    return entry;
}

std::string AlgorithmMetaStore::idToFileName( const std::string &id )
{
    // Sanitize EVERY character outside the portable filename set, not just
    // ':'/'_': an id containing '/' or ".." used to escape the sidecar
    // directory when exportCatalog joined it to outDir. The replacements keep
    // the historical "rs:spectral_index" -> "rs-spectral-index.json" form.
    std::string name;
    name.reserve( id.size() );
    for ( const char c : id )
    {
        const bool portable = ( c >= 'A' && c <= 'Z' ) || ( c >= 'a' && c <= 'z' )
                              || ( c >= '0' && c <= '9' ) || c == '-' || c == '.';
        name.push_back( portable ? c : '-' );
    }
    if ( name.empty() || name == "." || name == ".." )
        name = "algorithm";
    return name + ".json";
}

std::string AlgorithmMetaStore::primaryDataKind( const std::vector<PortDescriptor> &ports )
{
    // Raster/vector remain primary even when JSON diagnostics precede the
    // spatial artifact in the output list.
    for ( const auto &port : ports )
    {
        const std::string kind = dataTypeToString( port.type );
        if ( kind == "Raster" )
            return "raster";
        if ( kind == "Vector" )
            return "vector";
    }
    for ( const auto &port : ports )
    {
        const std::string kind = dataTypeToString( port.type );
        if ( kind == "Table" )
            return "table";
        if ( kind == "Json" )
            return "json";
    }
    return "";
}

AlgorithmMetaEntry AlgorithmMetaStore::entryFromDescriptor( const AlgorithmDescriptor &desc )
{
    AlgorithmMetaEntry entry;
    entry.id = desc.id;
    entry.task = desc.agentMetadata.taskFamily;
    entry.notes = desc.agentMetadata.notes;
    entry.tags = desc.agentMetadata.tags;
    if ( desc.agentMetadata.gpuDeclared )
    {
        entry.gpu = desc.agentMetadata.gpuAccelerated;
        entry.gpuDeclared = true;
    }
    if ( desc.agentMetadata.accuracy >= 0.0 )
    {
        entry.accuracy = desc.agentMetadata.accuracy;
    }
    entry.input = primaryDataKind( desc.inputs );
    entry.output = primaryDataKind( desc.outputs );
    return entry;
}

std::string AlgorithmMetaStore::serializeEntry( const AlgorithmMetaEntry &entry )
{
    Json::StreamWriterBuilder w;
    w["indentation"] = "  ";
    return Json::writeString( w, entry.toJson() );
}

std::map<std::string, std::string> AlgorithmMetaStore::generateCatalog(
    const std::vector<AlgorithmDescriptor> &descriptors )
{
    std::map<std::string, std::string> catalog;
    // The canonical filename is not injective ("rs:foo_bar" and
    // "rs:foo-bar" both map to rs-foo-bar.json) and case-insensitive
    // filesystems collapse ids that differ only by case. Detect either
    // collision and give the later id a deterministic hash-suffixed name
    // instead of silently overwriting its sidecar.
    std::map<std::string, std::string> ownerByFoldedName;
    for ( const auto &desc : descriptors )
    {
        if ( desc.agentMetadata.taskFamily.empty() )
            continue;
        const AlgorithmMetaEntry entry = entryFromDescriptor( desc );
        std::string filename = idToFileName( desc.id );
        const std::string folded = QString::fromStdString( filename ).toLower().toStdString();
        const auto owner = ownerByFoldedName.find( folded );
        if ( owner != ownerByFoldedName.end() && owner->second != desc.id )
        {
            const std::string stem = filename.substr( 0, filename.size() - 5 ); // strip .json
            filename = stem + "-" + idSuffix( desc.id ) + ".json";
        }
        ownerByFoldedName[folded] = desc.id;
        catalog[filename] = serializeEntry( entry );
    }
    return catalog;
}

int AlgorithmMetaStore::exportCatalog( const std::string &outDir,
                                      const std::vector<AlgorithmDescriptor> &descriptors,
                                      std::string *error )
{
    const QDir dir( QString::fromStdString( outDir ) );
    if ( !dir.exists() && !QDir().mkpath( QString::fromStdString( outDir ) ) )
    {
        if ( error )
            *error = "Cannot create directory: " + outDir;
        return -1;
    }

    const auto catalog = generateCatalog( descriptors );
    for ( const auto &[filename, content] : catalog )
    {
        const std::string target = dir.filePath( QString::fromStdString( filename ) ).toStdString();
        try
        {
            // Stage in the target directory and atomically publish per member.
            // A failure in a later sidecar can no longer leave a truncated
            // earlier sidecar at its final name (the crash window is the old
            // file or the new file, never a half-written one).
            sicnu::geo::atomic_fs::writeFileAtomic( target, [&content]( const std::string &staged ) {
                std::ofstream out( staged, std::ios::binary | std::ios::trunc );
                if ( !out )
                    throw std::system_error( std::make_error_code( std::errc::io_error ),
                                             "cannot open staged sidecar" );
                out.write( content.data(), static_cast<std::streamsize>( content.size() ) );
                out.flush();
                if ( !out )
                    throw std::system_error( std::make_error_code( std::errc::io_error ),
                                             "short write to staged sidecar" );
            } );
        }
        catch ( const std::exception &e )
        {
            if ( error )
                *error = "Cannot write " + target + ": " + e.what();
            return -1;
        }
    }
    return static_cast<int>( catalog.size() );
}

} // namespace sicnu::processing
