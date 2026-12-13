// src/agent/harness/context_ledger.cpp
#include "context_ledger.h"

#include <QDateTime>
#include <QFileInfo>
#include <QMutexLocker>

#include <algorithm>

namespace sicnu::agent::harness {

namespace {

constexpr int kMaxPlanBindings = 8;
constexpr int kMaxDecisions = 20;
constexpr int kMaxUnderstandingEntries = 32;

QString nowIso()
{
  return QDateTime::currentDateTimeUtc().toString( Qt::ISODate );
}


} // namespace

ContextLedger &ContextLedger::instance()
{
  static ContextLedger ledger;
  return ledger;
}

void ContextLedger::recordPlanBinding( const std::string &runId, const std::string &planId,
                                       const std::string &goal, const std::string &intent,
                                       const std::string &verificationStatus,
                                       const std::string &planFingerprint,
                                       const Json::Value &compilerMeta )
{
  QMutexLocker locker( &mMutex );
  // Re-binding an existing run updates in place (verification status changes
  // as the run completes). A re-plan on the same run must also refresh the
  // identity the ledger reports: a binding still naming plan-1 after the run
  // executed plan-2 is a stale-truth hazard (R26). Empty identity values
  // keep the previous record — status-only updates pass "".
  for ( Json::ArrayIndex i = 0; i < mPlanBindings.size(); ++i )
  {
    if ( mPlanBindings[i].get( "run_id", "" ).asString() == runId )
    {
      if ( !planId.empty() )
        mPlanBindings[i]["plan_id"] = planId;
      if ( !goal.empty() )
        mPlanBindings[i]["goal"] = goal;
      if ( !intent.empty() )
        mPlanBindings[i]["intent"] = intent;
      mPlanBindings[i]["verification_status"] = verificationStatus;
      if ( !planFingerprint.empty() )
        mPlanBindings[i]["plan_fingerprint"] = planFingerprint;
      if ( compilerMeta.isObject() && !compilerMeta.empty() )
        mPlanBindings[i]["workflow_ir"] = compilerMeta;
      mPlanBindings[i]["updated_at"] = nowIso().toStdString();
      return;
    }
  }
  Json::Value binding( Json::objectValue );
  binding["run_id"] = runId;
  binding["plan_id"] = planId;
  binding["goal"] = goal;
  binding["intent"] = intent;
  binding["verification_status"] = verificationStatus;
  if ( !planFingerprint.empty() )
    binding["plan_fingerprint"] = planFingerprint;
  if ( compilerMeta.isObject() && !compilerMeta.empty() )
    binding["workflow_ir"] = compilerMeta;
  binding["bound_at"] = nowIso().toStdString();
  mPlanBindings.append( binding );
  while ( mPlanBindings.size() > kMaxPlanBindings )
    mPlanBindings.removeIndex( 0, nullptr );
}

Json::Value ContextLedger::planBindings() const
{
  QMutexLocker locker( &mMutex );
  return mPlanBindings;
}

std::string ContextLedger::recordDecision( const std::string &kind,
                                           const std::string &subject,
                                           const std::string &status,
                                           const std::string &note,
                                           const Json::Value &candidates )
{
  QMutexLocker locker( &mMutex );
  Json::Value decision( Json::objectValue );
  decision["id"] = "decision-" + std::to_string( mNextDecisionId++ );
  decision["kind"] = kind;
  decision["subject"] = subject;
  decision["status"] = status;
  decision["note"] = note;
  if ( candidates.isArray() )
    decision["candidates"] = candidates;
  decision["recorded_at"] = nowIso().toStdString();
  mDecisions.append( decision );
  while ( mDecisions.size() > kMaxDecisions )
    mDecisions.removeIndex( 0, nullptr );
  return decision["id"].asString();
}

bool ContextLedger::resolveDecision( const std::string &decisionId, const std::string &chosen )
{
  QMutexLocker locker( &mMutex );
  for ( Json::ArrayIndex i = 0; i < mDecisions.size(); ++i )
  {
    if ( mDecisions[i].get( "id", "" ).asString() == decisionId )
    {
      mDecisions[i]["status"] = "resolved";
      if ( !chosen.empty() )
        mDecisions[i]["chosen"] = chosen;
      mDecisions[i]["resolved_at"] = nowIso().toStdString();
      return true;
    }
  }
  return false;
}

Json::Value ContextLedger::decisions() const
{
  QMutexLocker locker( &mMutex );
  // Unresolved first (stable), so the agent sees open work before history.
  Json::Value unresolved( Json::arrayValue );
  Json::Value resolved( Json::arrayValue );
  for ( const Json::Value &decision : mDecisions )
  {
    if ( decision.get( "status", "" ).asString() == "resolved" )
      resolved.append( decision );
    else
      unresolved.append( decision );
  }
  for ( const Json::Value &decision : resolved )
    unresolved.append( decision );
  return unresolved;
}

void ContextLedger::cacheUnderstanding( const QString &keyToken,
                                        const Json::Value &understanding )
{
  QMutexLocker locker( &mMutex );
  const std::string key = keyToken.toStdString();
  for ( Json::ArrayIndex i = 0; i < mUnderstandingKeys.size(); ++i )
  {
    if ( mUnderstandingKeys[i].asString() == key )
    {
      // Refreshing a key is a use: move it to the newest end before the
      // bounded eviction pass. Updating in place would make the freshest
      // observation the next eviction victim whenever it was first cached.
      mUnderstandingKeys.removeIndex( i, nullptr );
      mUnderstandingDocs.removeIndex( i, nullptr );
      break;
    }
  }
  mUnderstandingKeys.append( key );
  mUnderstandingDocs.append( understanding );
  while ( mUnderstandingKeys.size() > kMaxUnderstandingEntries )
  {
    mUnderstandingKeys.removeIndex( 0, nullptr );
    mUnderstandingDocs.removeIndex( 0, nullptr );
  }
}

Json::Value ContextLedger::cachedUnderstanding( const QString &keyToken ) const
{
  QMutexLocker locker( &mMutex );
  const std::string key = keyToken.toStdString();
  for ( Json::ArrayIndex i = 0; i < mUnderstandingKeys.size(); ++i )
  {
    if ( mUnderstandingKeys[i].asString() == key )
      return mUnderstandingDocs[i];
  }
  return Json::Value();
}

void ContextLedger::recordAssetContext( const QString &path, const Json::Value &entity,
                                        const QString &observedKey, const Json::Value &summary )
{
  if ( path.isEmpty() )
    return;
  QMutexLocker locker( &mMutex );
  const std::string pathUtf8 = path.toStdString();
  for ( Json::ArrayIndex i = 0; i < mAssetContexts.size(); ++i )
  {
    if ( mAssetContexts[i].get( "path", "" ).asString() == pathUtf8 )
    {
      mAssetContexts[i]["entity"] = entity;
      mAssetContexts[i]["observed_key"] = observedKey.toStdString();
      mAssetContexts[i]["summary"] = summary;
      const QFileInfo currentInfo( path );
      if ( currentInfo.exists() )
        mAssetContexts[i]["observed_stat_key"] =
          ( path + QStringLiteral( "|f" ) + QString::number( currentInfo.size() ) +
            QStringLiteral( "|" ) +
            QString::number( currentInfo.lastModified().toMSecsSinceEpoch() ) ).toStdString();
      mAssetContexts[i]["recorded_at"] = nowIso().toStdString();
      return;
    }
  }
  Json::Value record( Json::objectValue );
  record["path"] = pathUtf8;
  record["entity"] = entity;
  record["observed_key"] = observedKey.toStdString();
  // Explicit key kind (adversarial review P3): a path containing "|f" must
  // never be misread as a stat key.
  record["observed_kind"] =
    ( observedKey.contains( QStringLiteral( "|r" ) ) &&
              !observedKey.contains( QStringLiteral( "|f" ) ) )
      ? "revision"
      : "stat";
  record["summary"] = summary;
  const QFileInfo currentInfo( path );
  if ( currentInfo.exists() )
    record["observed_stat_key"] =
      ( path + QStringLiteral( "|f" ) + QString::number( currentInfo.size() ) +
        QStringLiteral( "|" ) +
        QString::number( currentInfo.lastModified().toMSecsSinceEpoch() ) ).toStdString();
  record["recorded_at"] = nowIso().toStdString();
  mAssetContexts.append( record );
  while ( mAssetContexts.size() > kMaxUnderstandingEntries )
    mAssetContexts.removeIndex( 0, nullptr );
}

namespace {

/// True when the recorded observation key no longer matches the file on
/// disk. Keys are "<path>|r<revision>" for registered assets (staleness
/// authority is the catalog; only a vanished file can be detected here) and
/// "<path>|f<size>|<mtimeMs>" for unregistered files (stat identity).
bool assetContextStale( const std::string &path, const std::string &observedKey,
                        const std::string &kind, const std::string &observedStatKey )
{
  const QString qpath = QString::fromStdString( path );
  const QString key = QString::fromStdString( observedKey );
  const QFileInfo info( qpath );
  if ( !info.exists() )
    return true;
  // Stat keys fold (size, mtime): a rewritten file with a different size or
  // timestamp stales the record. Same-size, same-granularity rewrites are
  // NOT detectable (documented limitation — the catalog revision is the
  // authority for registered assets).
  const QString currentStat =
    qpath + QStringLiteral( "|f" ) + QString::number( info.size() ) + QStringLiteral( "|" ) +
    QString::number( info.lastModified().toMSecsSinceEpoch() );
  if ( kind == "stat" )
    return currentStat != key;
  // Revision-keyed assets cannot query the catalog from this low-level
  // ledger, but the record also keeps the stat identity observed when the
  // context was recorded. Re-imports that rewrite the file therefore stale
  // the context instead of riding forever on a revision snapshot this layer
  // cannot resolve.
  if ( kind == "revision" && !observedStatKey.empty() )
    return currentStat != QString::fromStdString( observedStatKey );
  return false;
}

} // namespace

Json::Value ContextLedger::assetContexts() const
{
  Json::Value records;
  {
    // Copy under the lock; the staleness stats run outside it so a slow
    // network filesystem cannot stall every ledger consumer (review P2).
    QMutexLocker locker( &mMutex );
    records = mAssetContexts;
  }
  Json::Value out( Json::arrayValue );
  for ( const Json::Value &record : records )
  {
    Json::Value entry = record;
    const std::string kind = record.get( "observed_kind", "stat" ).asString();
    entry["stale"] = assetContextStale( record.get( "path", "" ).asString(),
                                        record.get( "observed_key", "" ).asString(), kind,
                                        record.get( "observed_stat_key", "" ).asString() );
    out.append( entry );
  }
  return out;
}

void ContextLedger::recordModelContract( const std::string &modelId, const Json::Value &contract )
{
  if ( modelId.empty() || !contract.isObject() )
    return;
  QMutexLocker locker( &mMutex );
  for ( Json::ArrayIndex i = 0; i < mModelContracts.size(); ++i )
  {
    if ( mModelContracts[i].get( "model_id", "" ).asString() == modelId )
    {
      mModelContracts[i] = contract;
      mModelContracts[i]["model_id"] = modelId;
      mModelContracts[i]["recorded_at"] = nowIso().toStdString();
      return;
    }
  }
  Json::Value record = contract;
  record["model_id"] = modelId;
  record["recorded_at"] = nowIso().toStdString();
  mModelContracts.append( record );
  constexpr int kMaxModelContracts = 8;
  while ( mModelContracts.size() > kMaxModelContracts )
    mModelContracts.removeIndex( 0, nullptr );
}

Json::Value ContextLedger::modelContracts() const
{
  QMutexLocker locker( &mMutex );
  return mModelContracts;
}

void ContextLedger::recordRunSummary( const std::string &runId, const Json::Value &summary,
                                      int approxTokens )
{
  if ( runId.empty() || !summary.isObject() )
    return;
  const int cost = std::max( 1, approxTokens );
  QMutexLocker locker( &mMutex );
  for ( Json::ArrayIndex i = 0; i < mRunSummaries.size(); ++i )
  {
    if ( mRunSummaries[i].get( "run_id", "" ).asString() == runId )
    {
      mRunSummaryTokens -= mRunSummaries[i].get( "approx_tokens", 1 ).asInt();
      mRunSummaries.removeIndex( i, nullptr );
      break;
    }
  }
  Json::Value record = summary;
  record["run_id"] = runId;
  record["approx_tokens"] = cost;
  record["recorded_at"] = nowIso().toStdString();
  mRunSummaries.append( record );
  mRunSummaryTokens += cost;
  // Evict oldest-first until BOTH bounds hold (count and token budget).
  while ( mRunSummaries.size() > 1 &&
          ( static_cast<int>( mRunSummaries.size() ) > kMaxRunSummaries ||
            mRunSummaryTokens > kRunSummaryTokenBudget ) )
  {
    mRunSummaryTokens -= mRunSummaries[0].get( "approx_tokens", 1 ).asInt();
    mRunSummaries.removeIndex( 0, nullptr );
  }
  // Degenerate single-oversized-summary case: keep the newest entry even
  // when it alone exceeds the budget — the bound is never allowed to drop
  // the only summary (callers bound their summaries; this is a backstop).
}

Json::Value ContextLedger::runSummaries() const
{
  QMutexLocker locker( &mMutex );
  // Newest first: the most recent evidence is what a continuing conversation
  // needs first.
  Json::Value out( Json::arrayValue );
  for ( int i = static_cast<int>( mRunSummaries.size() ) - 1; i >= 0; --i )
    out.append( mRunSummaries[static_cast<Json::ArrayIndex>( i )] );
  return out;
}

int ContextLedger::runSummaryTokens() const
{
  QMutexLocker locker( &mMutex );
  return mRunSummaryTokens;
}

} // namespace sicnu::agent::harness
