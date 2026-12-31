// src/repair_planner/repair_state.cpp
#include "repair_state.h"

#include "platform/digest.h" // former repair_planner digest wrapper (removed by standing-gates-green)

#include <algorithm>
#include <set>

namespace sicnu::repair {

namespace {

Json::Value recordsToJson( const std::vector<RepairPlanningRecord> &records )
{
    Json::Value array( Json::arrayValue );
    for ( const RepairPlanningRecord &record : records )
    {
        Json::Value entry( Json::objectValue );
        entry["subject"] = record.subject;
        entry["findings_digest"] = record.findingsDigest;
        entry["plan_id"] = record.planId;
        entry["plan_fingerprint"] = record.planFingerprint;
        entry["status"] = record.status;
        entry["sequence"] = static_cast<Json::Int64>( record.sequence );
        array.append( entry );
    }
    return array;
}

/// The state digest covers everything a reader would trust: every record and
/// the eviction count. Any byte-level mutation of history changes it.
std::string stateDigest( const std::vector<RepairPlanningRecord> &records,
                         long long evicted )
{
    Json::Value content( Json::objectValue );
    content["records"] = recordsToJson( records );
    content["evicted"] = static_cast<Json::Int64>( evicted );
    std::string hex = sicnu::digest::sha256Hex( jsonToString( content ) );
    hex.resize( 16 );
    return hex;
}

bool isHex16( const std::string &text )
{
    if ( text.size() != 16 )
        return false;
    for ( char c : text )
    {
        const bool hex = ( c >= '0' && c <= '9' ) || ( c >= 'a' && c <= 'f' );
        if ( !hex )
            return false;
    }
    return true;
}

bool validRecord( const RepairPlanningRecord &record )
{
    // The sequence is the caller-supplied eviction order; a negative value
    // is a broken clock, not a legal record — fail closed so garbage input
    // cannot silently jump the eviction queue.
    return record.sequence >= 0 && !record.subject.empty() &&
           isHex16( record.findingsDigest ) && !record.planId.empty() &&
           isHex16( record.planFingerprint ) &&
           record.planId == "srp-" + record.planFingerprint &&
           isKnownPlanStatus( record.status );
}

} // namespace

void RepairPlanningState::evictIfNeeded()
{
    while ( mRecords.size() > kCapacity )
    {
        // Deterministic: the lowest-sequence record goes first.
        auto oldest = std::min_element( mRecords.begin(), mRecords.end(),
                                        []( const RepairPlanningRecord &a,
                                           const RepairPlanningRecord &b ) {
                                            return a.sequence < b.sequence;
                                        } );
        mRecords.erase( oldest );
        ++mEvicted;
    }
}

bool RepairPlanningState::record( const RepairPlanningRecord &record, RepairError &error )
{
    if ( !validRecord( record ) )
    {
        error = RepairError{ "invalid_state",
                             "planning record is missing required fields or carries "
                             "unknown statuses/digest shapes" };
        return false;
    }
    for ( const RepairPlanningRecord &existing : mRecords )
    {
        if ( existing.subject == record.subject &&
             existing.findingsDigest == record.findingsDigest )
        {
            if ( existing.planFingerprint == record.planFingerprint &&
                 existing.planId == record.planId )
                return true; // idempotent replay of the same planning outcome
            error = RepairError{ "invalid_state",
                                 "conflicting plan identity for the same "
                                 "(subject, findings digest)" };
            return false;
        }
    }
    mRecords.push_back( record );
    evictIfNeeded();
    return true;
}

bool RepairPlanningState::contains( const std::string &subject,
                                    const std::string &findingsDigest ) const
{
    for ( const RepairPlanningRecord &record : mRecords )
    {
        if ( record.subject == subject && record.findingsDigest == findingsDigest )
            return true;
    }
    return false;
}

RepairPlanningState::Verify RepairPlanningState::verifyPlan( const Json::Value &planDoc ) const
{
    RepairPlan parsed;
    RepairError error;
    if ( !readRepairPlanForVerification( planDoc, parsed, error ) )
        return Verify::Invalid;
    const RepairPlanningRecord *matched = nullptr;
    for ( const RepairPlanningRecord &record : mRecords )
    {
        if ( record.planId == parsed.planId )
        {
            matched = &record;
            break;
        }
    }
    if ( matched == nullptr )
        return Verify::Unknown;
    return matched->planFingerprint == repairPlanFingerprint( parsed ) ? Verify::Match
                                                                      : Verify::Tampered;
}

bool RepairPlanningState::resultDigestMatches( const Json::Value &resultDoc ) const
{
    if ( !resultDoc.isObject() || !resultDoc["kind"].isString() ||
         resultDoc["kind"].asString() != "repair_result" )
        return false;
    const std::string planId =
        resultDoc["plan_id"].isString() ? resultDoc["plan_id"].asString() : std::string();
    const std::string digest = resultDoc["findings_digest"].isString()
                                   ? resultDoc["findings_digest"].asString()
                                   : std::string();
    if ( planId.empty() || digest.empty() )
        return false;
    for ( const RepairPlanningRecord &record : mRecords )
    {
        if ( record.planId == planId )
            return record.findingsDigest == digest;
    }
    return false;
}

std::size_t RepairPlanningState::size() const
{
    return mRecords.size();
}

std::size_t RepairPlanningState::capacity() const
{
    return kCapacity;
}

long long RepairPlanningState::evictedCount() const
{
    return mEvicted;
}

Json::Value RepairPlanningState::toJson() const
{
    Json::Value doc( Json::objectValue );
    doc["kind"] = "repair_planning_state";
    doc["schema_version"] = "1.0";
    doc["capacity"] = static_cast<Json::Int64>( kCapacity );
    doc["evicted"] = static_cast<Json::Int64>( mEvicted );
    doc["records"] = recordsToJson( mRecords );
    doc["state_digest"] = stateDigest( mRecords, mEvicted );
    return doc;
}

bool RepairPlanningState::fromJson( const Json::Value &doc, RepairPlanningState &out,
                                    RepairError &error )
{
    out = RepairPlanningState{};
    if ( !doc.isObject() || !doc["kind"].isString() ||
         doc["kind"].asString() != "repair_planning_state" )
    {
        error = RepairError{ "invalid_document", "not a repair_planning_state document" };
        return false;
    }
    if ( !doc["schema_version"].isString() ||
         doc["schema_version"].asString() != "1.0" )
    {
        error = RepairError{ "unsupported_version",
                             "unsupported repair_planning_state schema version" };
        return false;
    }
    const Json::Value &records = doc["records"];
    if ( !records.isArray() )
    {
        error = RepairError{ "invalid_document", "records must be an array" };
        return false;
    }
    std::vector<RepairPlanningRecord> parsed;
    std::set<std::pair<std::string, std::string>> seen;
    for ( const Json::Value &entry : records )
    {
        if ( !entry.isObject() || !entry["subject"].isString() ||
             !entry["findings_digest"].isString() || !entry["plan_id"].isString() ||
             !entry["plan_fingerprint"].isString() || !entry["status"].isString() ||
             !entry["sequence"].isInt64() )
        {
            error = RepairError{ "invalid_document",
                                 "record fields have unexpected JSON types" };
            return false;
        }
        RepairPlanningRecord record;
        record.subject = entry["subject"].asString();
        record.findingsDigest = entry["findings_digest"].asString();
        record.planId = entry["plan_id"].asString();
        record.planFingerprint = entry["plan_fingerprint"].asString();
        record.status = entry["status"].asString();
        record.sequence = entry["sequence"].asInt64();
        parsed.push_back( record );
    }
    if ( !doc["evicted"].isInt64() || !doc["state_digest"].isString() )
    {
        error = RepairError{ "invalid_document",
                             "state counters have unexpected JSON types" };
        return false;
    }
    const long long evicted = doc["evicted"].asInt64();
    if ( evicted < 0 )
    {
        error = RepairError{ "invalid_document", "negative eviction count" };
        return false;
    }
    if ( parsed.size() > kCapacity )
    {
        error = RepairError{ "invalid_document",
                             "record count exceeds the state capacity" };
        return false;
    }
    const std::string expectedDigest = doc["state_digest"].asString();
    if ( expectedDigest != stateDigest( parsed, evicted ) )
    {
        error = RepairError{ "tampered_state",
                             "state digest mismatch: the recorded history was modified" };
        return false;
    }
    // Digest integrity comes first: once the serialized history is known to
    // be the one the digest covers, semantic corruption is invalid_document.
    // Checking semantics first would misclassify one-byte tampering as a
    // schema error and weaken the tamper evidence.
    for ( const RepairPlanningRecord &record : parsed )
    {
        if ( !validRecord( record ) )
        {
            error = RepairError{ "invalid_document", "record failed validation" };
            return false;
        }
        const auto key = std::make_pair( record.subject, record.findingsDigest );
        if ( !seen.insert( key ).second )
        {
            error = RepairError{ "invalid_document",
                                 "duplicate (subject, findings digest) record" };
            return false;
        }
    }
    out.mRecords = std::move( parsed );
    out.mEvicted = evicted;
    return true;
}

} // namespace sicnu::repair
