// report.cpp — see report.h for why the roll-up has two levels.

#include "verification/report.h"

#include "verification/canonical_json.h"
#include "verification/digest.h"
#include "verification/failure_codes.h"
#include "verification/spec.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace sicnu::verification
{

namespace
{

void addUniqueSorted( std::vector<std::string> &target, const std::string &value )
{
    if ( value.empty() )
    {
        return;
    }
    target.push_back( value );
    std::sort( target.begin(), target.end() );
    target.erase( std::unique( target.begin(), target.end() ), target.end() );
}

CheckStatus statusOf( const std::vector<CheckResult> &results, const std::string &checkId,
                      CheckStatus fallback )
{
    // Worst-wins across EVERY result carrying the id (R18-E V2): a
    // first-match scan let a duplicate [x(Pass), x(Fail)] roll up as Pass
    // while the counters accused the fail. The runner now refuses duplicate
    // ids outright; this is the defensive layer for hand-assembled result
    // sets that bypass it.
    bool found = false;
    CheckStatus combined = CheckStatus::Pass;
    for ( const CheckResult &result : results )
    {
        if ( result.checkId == checkId )
        {
            combined = found ? combineStatus( combined, result.status ) : result.status;
            found = true;
        }
    }
    return found ? combined : fallback;
}

std::vector<ReplanClass> replanClassesFor( const std::vector<std::string> &codes )
{
    std::vector<ReplanClass> classes;
    for ( const std::string &code : codes )
    {
        const ReplanClass candidate = replanClassForCode( code );
        if ( std::find( classes.begin(), classes.end(), candidate ) == classes.end() )
        {
            classes.push_back( candidate );
        }
    }
    std::sort( classes.begin(), classes.end(), []( ReplanClass left, ReplanClass right )
               { return static_cast<int>( left ) < static_cast<int>( right ); } );
    return classes;
}

Json::Value stringArray( const std::vector<std::string> &values )
{
    Json::Value array{ Json::arrayValue };
    for ( const std::string &value : values )
    {
        array.append( value );
    }
    return array;
}

bool readStringArray( const Json::Value &json, const char *name, std::vector<std::string> &out,
                      std::string &error )
{
    out.clear();
    if ( !json.isMember( name ) )
    {
        return true;
    }
    if ( !json[name].isArray() )
    {
        error = std::string( "member '" ) + name + "' must be an array";
        return false;
    }
    for ( const Json::Value &entry : json[name] )
    {
        if ( !entry.isString() )
        {
            error = std::string( "every entry of '" ) + name + "' must be a string";
            return false;
        }
        out.emplace_back( entry.asString() );
    }
    return true;
}

} // namespace

Json::Value NodeOutcome::toJson() const
{
    Json::Value json{ Json::objectValue };
    json["node_id"] = nodeId;
    json["status"] = statusToWire( status );
    json["check_ids"] = stringArray( checkIds );
    json["failure_codes"] = stringArray( failureCodes );
    json["promoted_check_ids"] = stringArray( promotedCheckIds );
    return json;
}

bool NodeOutcome::fromJson( const Json::Value &json, NodeOutcome &out, std::string &error )
{
    if ( !json.isObject() )
    {
        error = "a node outcome must be an object";
        return false;
    }
    NodeOutcome loaded;
    if ( json.isMember( "node_id" ) )
    {
        if ( !json["node_id"].isString() )
        {
            error = "member 'node_id' must be a string";
            return false;
        }
        loaded.nodeId = json["node_id"].asString();
    }
    if ( json.isMember( "status" ) )
    {
        if ( !json["status"].isString() ||
             !statusFromWire( json["status"].asString(), loaded.status ) )
        {
            error = "member 'status' must be one of pass|fail|indeterminate";
            return false;
        }
    }
    if ( !readStringArray( json, "check_ids", loaded.checkIds, error ) ||
         !readStringArray( json, "failure_codes", loaded.failureCodes, error ) ||
         !readStringArray( json, "promoted_check_ids", loaded.promotedCheckIds, error ) )
    {
        return false;
    }
    out = std::move( loaded );
    return true;
}

Json::Value TaskOutcome::toJson() const
{
    Json::Value json{ Json::objectValue };
    json["status"] = statusToWire( status );
    json["blocking_nodes"] = stringArray( blockingNodes );
    json["first_blocking_node"] = firstBlockingNode;
    json["failure_codes"] = stringArray( failureCodes );

    Json::Value replanArray{ Json::arrayValue };
    for ( ReplanClass replanClass : replanClasses )
    {
        replanArray.append( replanClassToWire( replanClass ) );
    }
    json["replan_classes"] = replanArray;
    return json;
}

bool TaskOutcome::fromJson( const Json::Value &json, TaskOutcome &out, std::string &error )
{
    if ( !json.isObject() )
    {
        error = "a task outcome must be an object";
        return false;
    }
    TaskOutcome loaded;
    if ( json.isMember( "status" ) )
    {
        if ( !json["status"].isString() ||
             !statusFromWire( json["status"].asString(), loaded.status ) )
        {
            error = "member 'status' must be one of pass|fail|indeterminate";
            return false;
        }
    }
    if ( !readStringArray( json, "blocking_nodes", loaded.blockingNodes, error ) ||
         !readStringArray( json, "failure_codes", loaded.failureCodes, error ) )
    {
        return false;
    }
    if ( json.isMember( "first_blocking_node" ) )
    {
        if ( !json["first_blocking_node"].isString() )
        {
            error = "member 'first_blocking_node' must be a string";
            return false;
        }
        loaded.firstBlockingNode = json["first_blocking_node"].asString();
    }
    if ( json.isMember( "replan_classes" ) )
    {
        if ( !json["replan_classes"].isArray() )
        {
            error = "member 'replan_classes' must be an array";
            return false;
        }
        std::set<ReplanClass> seen;
        for ( const Json::Value &entry : json["replan_classes"] )
        {
            if ( !entry.isString() )
            {
                error = "every entry of 'replan_classes' must be a string";
                return false;
            }
            const std::string wire = entry.asString();
            ReplanClass parsed = ReplanClass::None;
            if ( wire == "none" )
            {
                parsed = ReplanClass::None;
            }
            else if ( wire == "retry" )
            {
                parsed = ReplanClass::Retry;
            }
            else if ( wire == "replan" )
            {
                parsed = ReplanClass::Replan;
            }
            else if ( wire == "abort" )
            {
                parsed = ReplanClass::Abort;
            }
            else
            {
                error = "unknown replan class '" + wire + "'";
                return false;
            }
            if ( seen.insert( parsed ).second )
            {
                loaded.replanClasses.push_back( parsed );
            }
        }
    }
    out = std::move( loaded );
    return true;
}

Json::Value BudgetUsage::toJson() const
{
    Json::Value json{ Json::objectValue };
    json["checks_evaluated"] = static_cast<Json::Int64>( checksEvaluated );
    json["checks_unevaluated"] = static_cast<Json::Int64>( checksUnevaluated );
    json["nodes"] = static_cast<Json::Int64>( nodes );
    json["max_evidence_bytes"] = static_cast<Json::Int64>( maxEvidenceBytes );
    json["max_depth_seen"] = maxDepthSeen;
    json["exceeded"] = exceeded;
    json["reasons"] = stringArray( reasons );
    return json;
}

bool BudgetUsage::fromJson( const Json::Value &json, BudgetUsage &out, std::string &error )
{
    if ( !json.isObject() )
    {
        error = "budget usage must be an object";
        return false;
    }
    BudgetUsage loaded;
    auto readCount = [ &json, &error ]( const char *name, std::size_t &target )
    {
        if ( !json.isMember( name ) )
        {
            return true;
        }
        // Range-guarded: asInt64() throws for uint64 above INT64_MAX, and a
        // hostile budget_usage member must be a typed refusal (#1447 family).
        // isIntegral() is false for bools, so the first clause refuses them;
        // the negative range check below mirrors requireCount — without it a
        // negative integer cast to size_t wraps into a huge positive count.
        if ( !json[name].isIntegral() || !json[name].isInt64() )
        {
            error = std::string( "member '" ) + name + "' must be a non-negative integer";
            return false;
        }
        const Json::Int64 count = json[name].asInt64();
        if ( count < 0 )
        {
            error = std::string( "member '" ) + name + "' must not be negative";
            return false;
        }
        target = static_cast<std::size_t>( count );
        return true;
    };
    if ( !readCount( "checks_evaluated", loaded.checksEvaluated ) ||
         !readCount( "checks_unevaluated", loaded.checksUnevaluated ) ||
         !readCount( "nodes", loaded.nodes ) ||
         !readCount( "max_evidence_bytes", loaded.maxEvidenceBytes ) )
    {
        return false;
    }
    if ( json.isMember( "max_depth_seen" ) )
    {
        if ( !json["max_depth_seen"].isIntegral() || !json["max_depth_seen"].isInt() )
        {
            error = "member 'max_depth_seen' must be an integer";
            return false;
        }
        loaded.maxDepthSeen = json["max_depth_seen"].asInt();
    }
    if ( json.isMember( "exceeded" ) )
    {
        if ( !json["exceeded"].isBool() )
        {
            error = "member 'exceeded' must be a boolean";
            return false;
        }
        loaded.exceeded = json["exceeded"].asBool();
    }
    if ( !readStringArray( json, "reasons", loaded.reasons, error ) )
    {
        return false;
    }
    out = std::move( loaded );
    return true;
}

NodeOutcome rollUpNode( const std::string &nodeId, const std::vector<std::string> &checkIds,
                        const std::vector<CheckResult> &results, IndeterminatePolicy policy )
{
    NodeOutcome outcome;
    outcome.nodeId = nodeId;
    outcome.checkIds = checkIds;

    if ( checkIds.empty() )
    {
        // A node whose postcondition nobody expressed is not a satisfied node.
        outcome.status = CheckStatus::Indeterminate;
        return outcome;
    }

    std::vector<std::pair<std::string, CheckStatus>> labelled;
    labelled.reserve( checkIds.size() );
    for ( const std::string &checkId : checkIds )
    {
        // A check we have no result for is treated as Indeterminate, not as
        // absent: it was declared, so it was meant to be answered.
        labelled.emplace_back( checkId, statusOf( results, checkId, CheckStatus::Indeterminate ) );
    }

    const RollupResult rolled = rollUp( labelled, policy );
    outcome.status = rolled.status;
    outcome.promotedCheckIds = rolled.promoted;

    for ( const auto &entry : labelled )
    {
        if ( entry.second == CheckStatus::Pass )
        {
            continue;
        }
        for ( const CheckResult &result : results )
        {
            if ( result.checkId != entry.first )
            {
                continue;
            }
            // Worst-wins above already folds every duplicate carrying this id;
            // the codes must do the same. Breaking after the first duplicate
            // would hide a contradictory failure in a hand-assembled report.
            addUniqueSorted( outcome.failureCodes, result.failureCode );
        }
    }

    return outcome;
}

TaskOutcome rollUpTask( const std::vector<NodeOutcome> &nodes )
{
    TaskOutcome task;
    if ( nodes.empty() )
    {
        // Zero nodes is zero evidence. Deliberately NO blocking node: there is
        // nothing to point at, and inventing a blocker would be the same genre
        // of dishonesty as inventing a pass.
        task.status = CheckStatus::Indeterminate;
        return task;
    }

    CheckStatus accumulated = nodes.front().status;
    for ( const NodeOutcome &node : nodes )
    {
        accumulated = combineStatus( accumulated, node.status );
        if ( node.status != CheckStatus::Pass )
        {
            task.blockingNodes.push_back( node.nodeId );
        }
        for ( const std::string &code : node.failureCodes )
        {
            addUniqueSorted( task.failureCodes, code );
        }
    }

    task.status = accumulated;
    task.firstBlockingNode = task.blockingNodes.empty() ? std::string() : task.blockingNodes.front();
    task.replanClasses = replanClassesFor( task.failureCodes );
    return task;
}

Json::Value VerificationReport::toJson() const
{
    Json::Value json{ Json::objectValue };
    json["schema"] = kVerificationReportSchema;
    json["schema_version"] = schemaVersion;
    json["spec_id"] = specId;
    json["spec_digest"] = specDigest;
    json["status"] = statusToWire( status );

    Json::Value resultArray{ Json::arrayValue };
    for ( const CheckResult &result : results )
    {
        resultArray.append( result.toJson() );
    }
    json["results"] = resultArray;

    Json::Value nodeArray{ Json::arrayValue };
    for ( const NodeOutcome &node : nodes )
    {
        nodeArray.append( node.toJson() );
    }
    json["nodes"] = nodeArray;

    json["outcome"] = outcome.toJson();
    json["budget_usage"] = budgetUsage.toJson();
    json["counters"] = counters.isObject() ? counters : Json::Value{ Json::objectValue };
    return json;
}

bool VerificationReport::fromJson( const Json::Value &json, VerificationReport &out,
                                   std::string &error )
{
    if ( !json.isObject() )
    {
        error = "a verification report must be an object";
        return false;
    }

    VerificationReport loaded;
    if ( json.isMember( "schema" ) )
    {
        if ( !json["schema"].isString() || json["schema"].asString() != kVerificationReportSchema )
        {
            error = "unsupported report schema (expected " +
                    std::string( kVerificationReportSchema ) + ")";
            return false;
        }
    }
    if ( json.isMember( "schema_version" ) )
    {
        // isInt(): asInt() throws outside int32 range — refuse with the typed
        // error instead (#1447 family).
        if ( !json["schema_version"].isIntegral() || !json["schema_version"].isInt() )
        {
            error = "member 'schema_version' must be an integer";
            return false;
        }
        loaded.schemaVersion = json["schema_version"].asInt();
        if ( loaded.schemaVersion != kVerificationReportSchemaVersion )
        {
            error = "unsupported report schema_version " + std::to_string( loaded.schemaVersion );
            return false;
        }
    }
    if ( json.isMember( "spec_id" ) )
    {
        if ( !json["spec_id"].isString() )
        {
            error = "member 'spec_id' must be a string";
            return false;
        }
        loaded.specId = json["spec_id"].asString();
    }
    if ( json.isMember( "spec_digest" ) )
    {
        if ( !json["spec_digest"].isString() )
        {
            error = "member 'spec_digest' must be a string";
            return false;
        }
        loaded.specDigest = json["spec_digest"].asString();
    }
    if ( json.isMember( "status" ) )
    {
        if ( !json["status"].isString() ||
             !statusFromWire( json["status"].asString(), loaded.status ) )
        {
            error = "member 'status' must be one of pass|fail|indeterminate";
            return false;
        }
    }
    if ( json.isMember( "results" ) )
    {
        if ( !json["results"].isArray() )
        {
            error = "member 'results' must be an array";
            return false;
        }
        for ( const Json::Value &entry : json["results"] )
        {
            CheckResult result;
            if ( !CheckResult::fromJson( entry, result, error ) )
            {
                return false;
            }
            loaded.results.push_back( std::move( result ) );
        }
    }
    if ( json.isMember( "nodes" ) )
    {
        if ( !json["nodes"].isArray() )
        {
            error = "member 'nodes' must be an array";
            return false;
        }
        for ( const Json::Value &entry : json["nodes"] )
        {
            NodeOutcome node;
            if ( !NodeOutcome::fromJson( entry, node, error ) )
            {
                return false;
            }
            loaded.nodes.push_back( std::move( node ) );
        }
    }
    if ( json.isMember( "outcome" ) && !TaskOutcome::fromJson( json["outcome"], loaded.outcome, error ) )
    {
        return false;
    }
    if ( json.isMember( "budget_usage" ) &&
         !BudgetUsage::fromJson( json["budget_usage"], loaded.budgetUsage, error ) )
    {
        return false;
    }
    if ( json.isMember( "counters" ) )
    {
        if ( !json["counters"].isObject() )
        {
            error = "member 'counters' must be an object";
            return false;
        }
        loaded.counters = json["counters"];
    }

    out = std::move( loaded );
    return true;
}

VerificationReport buildReport( const VerificationSpec &spec,
                                const std::vector<CheckResult> &results,
                                const NodeCheckMap &nodeChecks,
                                IndeterminatePolicy policy,
                                const BudgetUsage &usage )
{
    VerificationReport report;
    report.specId = spec.specId;
    report.specDigest = specDigest( spec );
    report.results = results;
    report.budgetUsage = usage;
    report.budgetUsage.nodes = nodeChecks.size();

    // No node structure means "one implicit scope", not "no scopes at all".
    //
    // These two are easily confused and the difference is load-bearing. If the
    // caller supplied no node mapping, the spec's checks still happened and the
    // task outcome must be rolled up from them; leaving report.nodes empty would
    // make rollUpTask() return Indeterminate with NO blocking node, so an agent
    // reading blockingNodes to decide what to replan would see an empty list and
    // could not tell "everything passed" from "something failed and nothing
    // carries it". That is the same genre of dishonesty as inventing a pass.
    //
    // Explicitly-supplied node structure is used as given. A mapping that is
    // present but names a node with no checks is left alone: rollUpNode() has
    // its own answer for a node whose postcondition is empty, and this function
    // is not the place to overrule it.
    if ( nodeChecks.empty() )
    {
        std::vector<std::string> ids;
        ids.reserve( results.size() );
        for ( const CheckResult &result : results )
        {
            ids.push_back( result.checkId );
        }
        const std::string nodeId = spec.specId.empty() ? std::string( "task" ) : spec.specId;
        report.nodes.push_back( rollUpNode( nodeId, ids, results, policy ) );
        report.budgetUsage.nodes = 1;
    }
    else
    {
        for ( const auto &entry : nodeChecks )
        {
            report.nodes.push_back( rollUpNode( entry.first, entry.second, results, policy ) );
        }
        report.budgetUsage.nodes = nodeChecks.size();
    }
    report.outcome = rollUpTask( report.nodes );

    // A result whose checkId no node claims must not vanish from the verdict.
    // The roll-up above folds only node statuses, so a Fail that the caller's
    // mapping forgot would leave status == Pass while counters accuse
    // (by_status.fail == 1) -- the headline disagreeing with the evidence it
    // carries. Folding the uncovered results in, worst-wins, keeps the lattice
    // honest — and the fold runs through the same rollUp() the nodes use, so
    // the IndeterminatePolicy applies to a forgotten check exactly as to a
    // mapped one, with the promotion recorded. There is deliberately no
    // blocking node for them: the gap belongs
    // to the map, not to any node, and inventing a blocker to point at would
    // be the same genre of dishonesty as inventing a pass. The gap is instead
    // surfaced with the spec-vocabulary code, so a reader can tell a coverage
    // defect from a data defect.
    if ( !nodeChecks.empty() )
    {
        std::set<std::string> covered;
        for ( const auto &entry : nodeChecks )
        {
            covered.insert( entry.second.begin(), entry.second.end() );
        }
        std::vector<std::pair<std::string, CheckStatus>> uncoveredLabelled;
        for ( const CheckResult &result : results )
        {
            if ( covered.count( result.checkId ) != 0 )
            {
                continue;
            }
            uncoveredLabelled.emplace_back( result.checkId, result.status );
        }
        if ( !uncoveredLabelled.empty() )
        {
            // Mirror rollUpNode: the policy promotion applies to uncovered
            // results too, before folding into the task outcome. Folding
            // raw statuses via combineStatus would let an uncovered
            // Indeterminate under IndeterminatePolicy::Fail stay Indeterminate
            // while a mapped one became Fail — the same check promoted or not
            // depending only on whether the caller's map remembered it.
            const RollupResult uncovered = rollUp( uncoveredLabelled, policy );
            report.outcome.status = combineStatus( report.outcome.status, uncovered.status );
            for ( const std::string &promotedId : uncovered.promoted )
            {
                // rollUpNode records promotions on the node's promoted_check_ids;
                // an uncovered result has no node, so the bookkeeping lives on
                // the result itself — a reader can tell "this failed" from
                // "we raised it to fail".
                for ( CheckResult &result : report.results )
                {
                    if ( result.checkId == promotedId )
                    {
                        result.promoted = true;
                    }
                }
            }
            for ( const auto &entry : uncoveredLabelled )
            {
                if ( entry.second == CheckStatus::Pass )
                {
                    continue;
                }
                for ( const CheckResult &result : results )
                {
                    if ( result.checkId == entry.first )
                    {
                        addUniqueSorted( report.outcome.failureCodes, result.failureCode );
                        break;
                    }
                }
            }
            addUniqueSorted( report.outcome.failureCodes, failure_codes::kSpecInvalid );
        }
    }

    report.status = report.outcome.status;

    // A budget overrun is a limitation on the run, not a property of the data.
    // If it is recorded only in `budgetUsage`, a caller can read `status ==
    // Pass` off a report whose own accounting says "I could not evaluate
    // everything I was asked to" -- the truncation fail-open, relocated from
    // the lattice into the bookkeeping. The check-level limits already push
    // their dropped checks to Indeterminate, so the roll-up catches them; the
    // NODE limit is enforced before any check runs and has no such carrier,
    // which is exactly why it needs this.
    if ( usage.exceeded && report.status == CheckStatus::Pass )
    {
        report.status = CheckStatus::Indeterminate;
        report.outcome.status = CheckStatus::Indeterminate;
        addUniqueSorted( report.outcome.failureCodes, failure_codes::kBudgetExceeded );
    }

    Json::Value byStatus{ Json::objectValue };
    byStatus["pass"] = 0;
    byStatus["fail"] = 0;
    byStatus["indeterminate"] = 0;

    Json::Value byKind{ Json::objectValue };
    for ( const CheckResult &result : results )
    {
        byStatus[ statusToWire( result.status ) ] = byStatus[ statusToWire( result.status ) ].asInt() + 1;
        if ( byKind.isMember( result.kind ) )
        {
            byKind[ result.kind ] = byKind[ result.kind ].asInt() + 1;
        }
        else
        {
            byKind[ result.kind ] = 1;
        }
    }

    report.counters = Json::Value{ Json::objectValue };
    report.counters["by_status"] = byStatus;
    report.counters["by_kind"] = byKind;
    report.counters["nodes"] = static_cast<Json::Int64>( report.nodes.size() );
    report.counters["checks"] = static_cast<Json::Int64>( results.size() );

    return report;
}

std::string reportDigest( const VerificationReport &report )
{
    std::string error;
    return canonicalDigestSha256( report.toJson(), error );
}

} // namespace sicnu::verification
