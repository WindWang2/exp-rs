#pragma once

#include "agent/llm_config_manager.h"
#include "agent/sicnu_agent_export.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>

namespace sicnu::agent::runtime
{

struct ConversationConfig
{
  LlmProviderProfile profile;
  QString sessionId;
  QString systemPrompt;
  QString toolRevision;
  /// Host snapshot: {name, canonicalId, description, parameters}. Names are
  /// explicit mappings; implementations must never reverse a sanitizer.
  QJsonArray tools;
  QString projectId;
  QJsonObject checkpoint;
};

/// Owns conversation transport/history only. The current Qt host owns tool
/// admission, approval, native execution and committed results. A settled
/// conversation does not imply that its native work has reached terminal.
class SICNU_AGENT_EXPORT AgentConversationRuntime : public QObject
{
    Q_OBJECT
  public:
    using QObject::QObject;
  virtual void startSession( const ConversationConfig &config ) = 0;
  /// Present a legacy pre-upgrade checkpoint as read-only display history
  /// without initializing any SDK session, submitting a prompt or replaying
  /// native work. Returns false when the checkpoint is not a history-only
  /// restore (wrong version); the caller then owns the typed refusal.
  virtual bool restoreHistoryOnly( const ConversationConfig &config ) { return false; }
  virtual bool submitPrompt( const QString &runId, const QString &text ) = 0;
    virtual bool completeTool( const QString &runId, const QString &callId,
                               const QJsonObject &result ) = 0;
    virtual void cancelRun() = 0;
    virtual void closeSession() = 0;
    virtual bool isReady() const = 0;
    /// The caller must first confirm this completed run has no owned native work.
    /// Native conversations do not provide a Pi checkpoint.
    virtual bool requestCheckpoint( const QString &, const QString & ) { return false; }

  signals:
    void ready();
    /// Observation only: accepted run, before queued provider work.
    void runStarted( const QString &runId );
    /// Provider invocation attempt, including compaction/failures; not an HTTP receipt.
    void modelRequestStarted( const QString &runId );
    void responseStarted( const QString &runId );
    void reasoningDelta( const QString &runId, const QString &text );
    void contentDelta( const QString &runId, const QString &text );
    /// OpenAI-shaped envelope with function.name set to the canonical ID.
    void toolCallRequested( const QString &runId, const QJsonObject &call,
                            const QString &toolRevision );
    void toolCallRefused( const QString &runId, const QJsonObject &detail );
    void cancelOwnedToolsRequested( const QString &runId );
    void statusChanged( const QString &runId, const QString &code );
    /// Delta envelope: {usage:{input,output,cacheRead,cacheWrite,totalTokens}}.
    /// Cumulative usage may also be present. Contains no pricing or request payload.
    void usageUpdated( const QString &runId, const QJsonObject &usage );
    void checkpointReady( const QString &runId, const QString &checkpointId, const QJsonObject &checkpoint );
    void checkpointFailed( const QString &runId, const QString &checkpointId, const QString &code );
    /// History-only restore: display data only. The checkpoint is never a
    /// live session and the payload never re-enters the runtime.
    void historyRestored( const QJsonObject &checkpoint );
    /// Error is a safe diagnostic, never a raw provider response/profile.
    void settled( const QString &runId, bool aborted, const QString &error );
};

} // namespace sicnu::agent::runtime
