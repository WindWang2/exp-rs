// src/agent_loop/session_journal.cpp
#include "session_journal.h"

#include "platform/portable.h"
#include "platform/durable_sidecar.h"

#include <json/reader.h>
#include <json/writer.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

namespace fs = std::filesystem;

namespace sicnu::agent_loop {
namespace {

std::string jsonToString( const Json::Value &doc )
{
    Json::StreamWriterBuilder builder;
    builder[ "commentStyle" ] = "None";
    builder[ "indentation" ] = "";
    return Json::writeString( builder, doc );
}

bool entryStageValid( const std::string &stage )
{
    return isKnownStageOrTerminal( stage );
}

bool sessionIdCharsetSafe( const std::string &id )
{
    if ( id.empty() || id.size() > 128 )
        return false;
    for ( const unsigned char c : id )
    {
        const bool ok = ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) ||
                        ( c >= '0' && c <= '9' ) || c == '.' || c == '_' || c == '-';
        if ( !ok )
            return false;
    }
    return id != "." && id != "..";
}

bool containsJsonComment( const std::string &body )
{
    bool inString = false;
    bool escaped = false;
    for ( std::size_t i = 0; i < body.size(); ++i )
    {
        const char c = body[ i ];
        if ( inString )
        {
            if ( escaped )
                escaped = false;
            else if ( c == '\\' )
                escaped = true;
            else if ( c == '"' )
                inString = false;
            continue;
        }
        if ( c == '"' )
        {
            inString = true;
            continue;
        }
        if ( c == '/' && i + 1 < body.size() &&
             ( body[ i + 1 ] == '/' || body[ i + 1 ] == '*' ) )
            return true;
    }
    return false;
}


bool writeFileAtomic( const fs::path &target, const std::string &body, std::string &error )
{
    // R6: the single sidecar write authority (platform/durable_sidecar.h)
    // owns the whole sequence this function used to re-implement — the
    // atomic_fs #1097 staging claim, the fsync-before-rename durability
    // gate, the single-replace publish (no remove-then-rename window), and
    // the best-effort directory fsync. Same externally-visible contract:
    // old-or-new complete journal, never a torn or missing one.
    const sicnu::platform::sidecar::WriteResult result = sicnu::platform::sidecar::write(
      { sicnu::portable::pathToUtf8( target ), body, "" } );
    if ( !result )
    {
        error = result.error;
        return false;
    }
    return true;
}
Json::Value entryToJson( const JournalEntry &entry )
{
    Json::Value doc( Json::objectValue );
    doc[ "seq" ] = Json::Value( static_cast< Json::Int64 >( entry.seq ) );
    doc[ "at" ] = Json::Value( static_cast< Json::Int64 >( entry.at ) );
    doc[ "stage" ] = entry.stage;
    doc[ "event" ] = entry.event;
    doc[ "payload" ] = entry.payload;
    if ( entry.decision )
        doc[ "decision" ] = entry.decision->toJson();
    return doc;
}

} // namespace

bool SessionJournal::isSafeSessionId( const std::string &sessionId )
{
    return sessionIdCharsetSafe( sessionId );
}

SessionJournal::SessionJournal( std::string sessionId, std::size_t maxEntries )
    : mSessionId( std::move( sessionId ) ), mMaxEntries( maxEntries )
{
}

bool SessionJournal::append( const std::string &event, const std::string &stage,
                             Json::Value payload, long long at,
                             std::optional< DecisionRecord > decision )
{
    if ( event.empty() || !entryStageValid( stage ) )
        return false;
    // A seq of INT64_MAX has no representable successor: consuming it here
    // would wrap mNextSeq negative and let the next append emit a
    // non-monotonic (negative) seq. Refuse instead — the journal document
    // is full (#WP05).
    if ( mNextSeq >= INT64_MAX )
        return false;
    JournalEntry entry;
    entry.seq = mNextSeq++;
    entry.at = at;
    entry.stage = stage;
    entry.event = event;
    entry.payload = std::move( payload );
    entry.decision = std::move( decision );
    mEntries.push_back( std::move( entry ) );
    while ( mEntries.size() > mMaxEntries )
    {
        // Size-capped eviction with ONE pin (#1463): resume's
        // goal-consistency guard rebuilds the session goal from the NEWEST
        // goal_normalization decision (journalledGoal, last write wins),
        // and that record is normally the session's FIRST entry — exactly
        // what a plain front-eviction drops first, silently disarming the
        // spliced-session protection. The oldest normalization stays
        // pinned unless a LATER one supersedes it; everything else evicts
        // oldest-first as before.
        auto victim = mEntries.begin();
        if ( mEntries.size() > 1 && victim->decision
             && victim->decision->stage == "goal_normalization" )
        {
            const bool superseded = std::any_of(
                std::next( victim ), mEntries.end(), []( const JournalEntry & e ) {
                    return e.decision && e.decision->stage == "goal_normalization";
                } );
            if ( !superseded )
                ++victim;
        }
        mEntries.erase( victim );
    }
    return true;
}

Json::Value SessionJournal::toJson() const
{
    Json::Value doc( Json::objectValue );
    doc[ "schema_version" ] = kSessionJournalSchemaVersion;
    doc[ "session_id" ] = mSessionId;
    doc[ "next_seq" ] = Json::Value( static_cast< Json::Int64 >( mNextSeq ) );
    Json::Value entries( Json::arrayValue );
    for ( const JournalEntry &entry : mEntries )
        entries.append( entryToJson( entry ) );
    doc[ "entries" ] = entries;
    return doc;
}

std::optional< SessionJournal > SessionJournal::fromJson( const Json::Value &doc,
                                                          std::string *error )
{
    auto fail = [ &error ]( const std::string &message ) {
        if ( error )
            *error = message;
        return std::optional< SessionJournal >{};
    };

    if ( !doc.isObject() )
        return fail( "session journal is not an object" );
    if ( !doc.isMember( "schema_version" ) || !doc[ "schema_version" ].isString() )
        return fail( "session journal: missing schema_version" );
    const std::string version = doc[ "schema_version" ].asString();
    if ( version != kSessionJournalSchemaVersion )
        return fail( "session journal: unsupported schema_version '" + version + "'" );

    std::string sessionId;
    if ( !doc.isMember( "session_id" ) || !doc[ "session_id" ].isString() )
        return fail( "session journal: missing session_id" );
    sessionId = doc[ "session_id" ].asString();
    if ( !sessionIdCharsetSafe( sessionId ) )
        return fail( "session journal: unsafe session_id" );

    if ( !doc.isMember( "entries" ) || !doc[ "entries" ].isArray() )
        return fail( "session journal: missing entries array" );
    // #1769: append() evicts past kMaxEntries, but a hostile on-disk
    // document used to load every entry. Refuse instead of building an
    // unbounded in-memory journal.
    if ( doc[ "entries" ].size() > kMaxEntries )
        return fail( "session journal: too many entries" );

    SessionJournal journal( sessionId );
    long long previousSeq = 0;
    for ( const Json::Value &entryDoc : doc[ "entries" ] )
    {
        if ( !entryDoc.isObject() )
            return fail( "session journal: entry is not an object" );
        JournalEntry entry;
        if ( !entryDoc.isMember( "seq" ) || !entryDoc[ "seq" ].isInt64() )
            return fail( "session journal: entry missing seq" );
        entry.seq = entryDoc[ "seq" ].asInt64();
        if ( entry.seq <= previousSeq )
            return fail( "session journal: entries are not monotonic" );
        previousSeq = entry.seq;

        if ( !entryDoc.isMember( "at" ) || !entryDoc[ "at" ].isInt64() )
            return fail( "session journal: entry missing at" );
        entry.at = entryDoc[ "at" ].asInt64();

        if ( !entryDoc.isMember( "stage" ) || !entryDoc[ "stage" ].isString() )
            return fail( "session journal: entry missing stage" );
        entry.stage = entryDoc[ "stage" ].asString();
        if ( !entryStageValid( entry.stage ) )
            return fail( "session journal: unknown stage '" + entry.stage + "'" );

        if ( !entryDoc.isMember( "event" ) || !entryDoc[ "event" ].isString() ||
             entryDoc[ "event" ].asString().empty() )
            return fail( "session journal: entry missing event" );
        entry.event = entryDoc[ "event" ].asString();

        entry.payload = entryDoc.get( "payload", Json::Value( Json::objectValue ) );

        if ( entryDoc.isMember( "decision" ) && !entryDoc[ "decision" ].isNull() )
        {
            std::string decisionError;
            const auto decision = DecisionRecord::fromJson( entryDoc[ "decision" ], &decisionError );
            if ( !decision )
                return fail( "session journal: " + decisionError );
            entry.decision = decision;
        }
        journal.mEntries.push_back( std::move( entry ) );
    }

    // The persisted next_seq is authoritative when present: eviction (the
    // size cap, or a custom maxEntries of 0 emptying the array) leaves
    // documents whose entries no longer determine it, and deriving
    // last+1 would REGRESS the counter into seq reuse (#WP05). It must
    // still be strictly past the last entry. next_seq == INT64_MAX is the
    // legal "seq space exhausted" state (R1 P3-3: a journal saved at the
    // exhaustion point must still LOAD — replay-only consumers keep the
    // evidence — while append() refuses safely instead of wrapping).
    if ( previousSeq >= INT64_MAX )
        return fail( "session journal: entry seq at the int64 limit; the "
                     "journal cannot accept further appends" );
    const long long derivedNextSeq = previousSeq + 1;
    if ( doc.isMember( "next_seq" ) )
    {
        if ( !doc[ "next_seq" ].isInt64() )
            return fail( "session journal: next_seq is not an integer" );
        const long long persistedNextSeq = doc[ "next_seq" ].asInt64();
        if ( persistedNextSeq <= previousSeq )
            return fail( "session journal: next_seq is not past the last entry" );
        journal.mNextSeq = persistedNextSeq;
    }
    else
    {
        journal.mNextSeq = derivedNextSeq;
    }
    return journal;
}

bool SessionJournal::save( const std::string &directory, std::string *error ) const
{
    if ( !sessionIdCharsetSafe( mSessionId ) )
    {
        if ( error )
            *error = "session journal: unsafe session_id '" + mSessionId + "'";
        return false;
    }

    std::error_code ec;
    const fs::path dir = sicnu::portable::pathFromUtf8( directory );
    fs::create_directories( dir, ec );
    if ( ec )
    {
        // The re-check must stay on the error_code overload: the throwing
        // fs::is_directory(status) turned an unrepresentable path (over-long,
        // ENAMETOOLONG) into an uncaught filesystem_error instead of the
        // documented graceful failure. The create error is snapshotted first
        // because a successful probe CLEARS ec — reporting ec.message()
        // after the probe would read "Success" when the directory exists as
        // a non-directory (EEXIST).
        const std::string createMessage = ec.message();
        std::error_code probe;
        if ( !fs::is_directory( dir, probe ) )
        {
            if ( error )
                *error = "cannot create directory " + directory + ": " + createMessage;
            return false;
        }
    }

    // Oversized documents persist through the deterministic compaction
    // projection (decisions preserved, payload bodies dropped).
    Json::Value doc = toJson();
    if ( static_cast< long >( jsonToString( doc ).size() ) > kMaxDocumentBytes )
        doc = compactProjection();

    std::string writeError;
    // The compaction projection above bounds the document in practice; the
    // explicit cap gives the authority a real bound with headroom over the
    // 1 MiB compaction threshold instead of its 32 MiB metadata default —
    // and load() refuses anything above the same cap.
    sicnu::platform::sidecar::WriteRequest journalWrite;
    journalWrite.targetPath = sicnu::portable::pathToUtf8( dir / ( mSessionId + ".json" ) );
    journalWrite.bytes = jsonToString( doc );
    journalWrite.lastGoodSuffix = "";
    journalWrite.maxBytes = kJournalWriteCapBytes;
    // Verify read-back off (WP-I): the journal is the largest payload on
    // this path (up to the 64 MiB cap) — a read-back would double peak I/O
    // and memory per save. Torn-write detection here is the load-side
    // fail-closed reader, not the write-side verify gate.
    journalWrite.verifyReadBack = false;
    const sicnu::platform::sidecar::WriteResult result =
      sicnu::platform::sidecar::write( journalWrite );
    if ( !result )
    {
        if ( error )
            *error = result.error;
        return false;
    }
    return true;
}

std::optional< SessionJournal > SessionJournal::load( const std::string &directory,
                                                      const std::string &sessionId,
                                                      std::string *error )
{
    if ( !sessionIdCharsetSafe( sessionId ) )
    {
        if ( error )
            *error = "session journal: unsafe session_id '" + sessionId + "'";
        return std::nullopt;
    }
    const fs::path path =
      sicnu::portable::pathFromUtf8( directory ) / ( sessionId + ".json" );
    std::error_code ec;
    if ( !fs::exists( path, ec ) )
    {
        if ( error )
            *error = "session journal: not found " + sicnu::portable::pathToUtf8( path );
        return std::nullopt;
    }

    // swarm-review LT2-2: stat-before-read. The write side never publishes
    // above kJournalWriteCapBytes, so a larger file is hostile input — a
    // typed fail-closed nullopt, never an unbounded rdbuf slurp.
    const auto fileSize = fs::file_size( path, ec );
    if ( ec || fileSize == static_cast< std::uintmax_t >( -1 )
         || fileSize > static_cast< std::uintmax_t >( kJournalWriteCapBytes ) )
    {
        if ( error )
            *error = "session journal: document exceeds the "
                     + std::to_string( kJournalWriteCapBytes ) + "-byte bound "
                     + sicnu::portable::pathToUtf8( path );
        return std::nullopt;
    }

    std::ifstream in( path, std::ios::binary );
    if ( !in )
    {
        if ( error )
            *error = "session journal: cannot open " + sicnu::portable::pathToUtf8( path );
        return std::nullopt;
    }
    // Bounded slurp (R30-T05): #1999 checked the byte count only AFTER an
    // unbounded `rdbuf()` read, so a file GROWING between the stat above
    // and the read still allocated whatever it had grown to before the
    // rejection fired. Reading in chunks that stop at cap+1 bounds the
    // allocation itself: the extra byte proves the document exceeds the
    // cap without ever holding more than cap+chunk.
    std::string body;
    {
        std::array<char, 64 * 1024> chunk{};
        while ( body.size() <= kJournalWriteCapBytes )
        {
            in.read( chunk.data(), static_cast<std::streamsize>( chunk.size() ) );
            const std::streamsize got = in.gcount();
            if ( got <= 0 )
                break;
            body.append( chunk.data(), static_cast<std::size_t>( got ) );
        }
    }
    if ( body.size() > kJournalWriteCapBytes )
    {
        if ( error )
            *error = "session journal: document exceeds the "
                     + std::to_string( kJournalWriteCapBytes ) + "-byte bound "
                     + sicnu::portable::pathToUtf8( path );
        return std::nullopt;
    }

    // Bounded parse for on-disk journal bytes (#1552): the document is
    // untrusted input, and jsoncpp's default builder bounds nothing — a
    // deeply-nested payload makes parse THROW Json::Exception ("Exceeded
    // stackLimit") instead of returning false, and an exception escaping
    // here would terminate the process rather than honor the documented
    // fail-closed nullopt. The 128 bound sits far above every legal
    // document (root → entries → entry → payload/decision are shallow).
    // jsoncpp 1.9.x still consumes comments before honoring allowComments=false
    // in this build, so strict input needs the lexical comment gate below.
    if ( containsJsonComment( body ) )
    {
        if ( error )
            *error = "session journal: corrupt document " +
                     sicnu::portable::pathToUtf8( path ) + ": comments are not allowed";
        return std::nullopt;
    }
    Json::CharReaderBuilder builder;
    builder[ "stackLimit" ] = 128;
    builder[ "failIfExtra" ] = true;
    builder[ "rejectDupKeys" ] = true;
    builder[ "allowComments" ] = false;
    Json::Value doc;
    std::string parseError;
    const std::unique_ptr< Json::CharReader > reader( builder.newCharReader() );
    try
    {
        if ( !reader->parse( body.data(), body.data() + body.size(), &doc, &parseError ) )
        {
            if ( error )
                *error = "session journal: corrupt document " +
                         sicnu::portable::pathToUtf8( path ) + ": " + parseError;
            return std::nullopt;
        }
    }
    catch ( const Json::Exception &exception )
    {
        if ( error )
            *error = "session journal: corrupt document " +
                     sicnu::portable::pathToUtf8( path ) + ": " + exception.what();
        return std::nullopt;
    }
    return fromJson( doc, error );
}

Json::Value SessionJournal::compactProjection() const
{
    Json::Value doc = toJson();
    for ( Json::Value &entry : doc[ "entries" ] )
    {
        // The terminal entry's payload IS the typed stop reason — replay()
        // reads it back as a string. Compacting it away made a
        // compacted-then-reloaded cancelled session lose its reason (the
        // terminal state survived, "why it stopped" did not), so that one
        // minimal piece of evidence is preserved (#WP06). Everything else
        // still compacts to {compacted, original_bytes}.
        const bool keepPayload = entry[ "event" ].asString() == "terminal"
                                 && entry[ "payload" ].isString();
        if ( keepPayload )
            continue;
        const long bytes = static_cast< long >( jsonToString( entry[ "payload" ] ).size() );
        Json::Value compacted( Json::objectValue );
        compacted[ "compacted" ] = true;
        compacted[ "original_bytes" ] = Json::Value( static_cast< Json::Int64 >( bytes ) );
        entry[ "payload" ] = compacted;
    }
    return doc;
}

SessionJournal::ReplayResult SessionJournal::replay() const
{
    ReplayResult result;
    result.entries = mEntries;
    for ( const JournalEntry &entry : mEntries )
    {
        if ( entry.event == "stage_enter" && isKnownStage( entry.stage ) )
        {
            result.finalStage = entry.stage;
            if ( entry.stage == stages::kReplan )
                ++result.replanCount;
        }
        else if ( entry.event == "terminal" && isKnownTerminalState( entry.stage ) )
        {
            result.terminalState = entry.stage;
            if ( entry.payload.isString() )
                result.stopReason = entry.payload.asString();
        }
    }
    return result;
}

} // namespace sicnu::agent_loop
