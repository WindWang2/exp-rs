#pragma once

#include "agent/sicnu_agent_export.h"

#include <QByteArray>
#include <QList>
#include <QString>

namespace sicnu::agent::runtime
{

/// Stable, nonsecret identities supplied by the current product host. No model
/// endpoint, profile, API key, prompt text or approval is accepted here.
struct SICNU_AGENT_EXPORT ConversationCheckpointBinding
{
  QString projectId;
  QString conversationId;
  QString sdkReceiptSha256;
  QString toolRevision;
  QString systemPromptSha256;
};

struct SICNU_AGENT_EXPORT ConversationCheckpointWriteResult
{
  /// A verify failure can follow publication; committed reports that distinction.
  bool committed = false;
  /// Empty on success, otherwise a fixed code for the product's translated UI.
  QString error;

  explicit operator bool() const { return committed && error.isEmpty(); }
};

/// Observed execution identity only. It is neither approval nor evidence of a
/// result. An empty task jobId remains unknown until a later observation.
struct SICNU_AGENT_EXPORT ConversationExecutionReference
{
  enum class Kind { Task, Pipeline };
  Kind kind = Kind::Task;
  qint64 nativeId = -1;
  QString jobId;
  QString processBootId;
};

struct SICNU_AGENT_EXPORT ConversationCheckpointLoadResult
{
  /// False means fresh state. A marker-only conversation has found == true.
  bool found = false;
  /// Compact JSON, already bound and checksum-verified. Empty if no checkpoint.
  /// The Node wrapper must still perform its full SDK entry/tree validation.
  QByteArray checkpointJson;
  QString checkpointSha256;
  /// "full" for the pinned runtime's checkpoints, "history-only" for legacy
  /// pre-upgrade snapshots. History-only data is display evidence: no runtime
  /// may initialize a session from it, submit a prompt or replay native work.
  QString restoreMode;
  /// The source runtime version when restoreMode is "history-only".
  QString migratedFrom;
  /// An interrupted run is evidence for native reconciliation, never a prompt
  /// or an instruction to re-execute a tool. It contains no execution arguments.
  QString interruptedRunId;
  QList<ConversationExecutionReference> executionRefs;
  QString error;

  explicit operator bool() const { return error.isEmpty(); }
};

/// Conversation workbench additions (GOAL 04 WP D): envelope-facts listing,
/// forking into a NEW conversation file and redacted Markdown/JSON export
/// (schema sicnu.conversation-export/1). Listing parses only the closed
/// product envelope (no SDK entry semantics — that stays the Node module's
/// job); forking never rewrites the source bytes; export re-redacts
/// credential-like keys and machine-absolute paths on top of the capture
/// scrub (GOAL autonomy default 5: exports only reach operator-chosen paths,
/// so the store returns the payload and the caller picks the destination).
struct SICNU_AGENT_EXPORT ConversationSummary
{
  QString projectId;
  QString conversationId;
  /// Checkpoint status field ("completed" for restorable conversations).
  QString status;
  QString piVersion;
  /// "full" or "history-only" per the version admission table.
  QString restoreMode;
  qint64 sizeBytes = 0;
  /// File modification time in epoch ms (0 when unreadable).
  qint64 savedAtMs = 0;
};

/// One selectable branch anchor in the session workbench. The id is the
/// checkpoint entry id; preview is bounded display text only (never a
/// credential-bearing payload).
struct SICNU_AGENT_EXPORT ConversationMessageSummary
{
  QString id;
  QString role;
  QString preview;
};

struct SICNU_AGENT_EXPORT ConversationForkResult
{
  bool committed = false;
  /// The derived conversation id (echoed back on success).
  QString newConversationId;
  /// Empty on success, otherwise a fixed code ("checkpoint_*" family —
  /// a missing or invalid source refuses the fork; the original stays intact).
  QString error;

  explicit operator bool() const { return committed && error.isEmpty(); }
};

struct SICNU_AGENT_EXPORT ConversationExportResult
{
  bool ok = false;
  /// Markdown or JSON payload per @p format; empty on failure.
  QByteArray payload;
  /// Empty on success, otherwise a fixed code.
  QString error;

  explicit operator bool() const { return ok && error.isEmpty(); }
};

/// Product-owned persistence only. No settings/profile discovery and no model,
/// task, approval or replay callbacks. The caller supplies an absolute private
/// product directory and redacts secrets before passing validated Node data.
///
/// One atomic state file contains both the last completed checkpoint and its
/// incomplete-run marker. Failed validation/overflow leaves old bytes intact.
/// Writes use the existing platform sidecar durability authority and a per-file
/// process lock. A corrupt/foreign state is refused, never overwritten or reset.
class SICNU_AGENT_EXPORT ConversationCheckpointStore final
{
  public:
    static constexpr qsizetype kMaxCheckpointBytes = 1024 * 1024;
    static constexpr qsizetype kMaxExecutionRefs = 256;
    /// The checkpoint cap excludes this closed envelope's bounded metadata.
    static constexpr qsizetype kMaxStoreBytes = kMaxCheckpointBytes + 256 * 1024;

    explicit ConversationCheckpointStore( const QString &absoluteDirectory );

    /// The caller requests this only after SDK settled/idle AND native host idle.
    /// checkpointJson must already pass the Node module's full entry validation
    /// and secret redaction. This facade checks the closed product envelope,
    /// the version admission table (pinned → full, legacy → history-only),
    /// stable bindings, size and final serialized payload checksum.
    ConversationCheckpointWriteResult saveCompleted(
      const ConversationCheckpointBinding &binding, const QByteArray &checkpointJson ) const;

    /// Persist before submitting a new prompt or admitting its first native
    /// task. Preserves the previous checkpoint; a different unresolved marker
    /// must be explicitly acknowledged before another run can begin.
    ConversationCheckpointWriteResult markRunStarted(
      const ConversationCheckpointBinding &binding, const QString &runId ) const;

    /// Merge safe native identities into the exact incomplete run. No task
    /// parameters, approvals, logs, profile or result payload is stored. Empty
    /// refs never prove zero executions; the dispatch-to-observation crash
    /// window remains explicitly unknown to recovery callers.
    ConversationCheckpointWriteResult recordOwnedExecutions(
      const ConversationCheckpointBinding &binding, const QString &runId,
      const QList<ConversationExecutionReference> &refs ) const;

    /// Called after the host has reconciled an interruption. Clears only the
    /// exact named marker, retaining the checkpoint and performing no execution.
    ConversationCheckpointWriteResult acknowledgeInterruption(
      const ConversationCheckpointBinding &binding, const QString &runId ) const;

    /// Read-only. Does not create the directory, remove markers or start work.
    ConversationCheckpointLoadResult load( const ConversationCheckpointBinding &binding ) const;

    // ── Conversation workbench (GOAL 04 WP D) ───────────────────────────
    /// Envelope-facts listing of the stored conversations, newest save first.
    /// @p projectId empty lists every project. Read-only; files that fail the
    /// envelope parse are skipped (never reset).
    QList<ConversationSummary> listConversations( const QString &projectId = QString() ) const;

    /// Chronological message anchors on the source checkpoint's leaf chain.
    /// Read-only; an unknown conversation returns an empty list. Used by the
    /// session workbench's "branch from message" selector.
    QList<ConversationMessageSummary> listMessages( const QString &projectId,
                                                    const QString &conversationId ) const;

    /// Derives a NEW conversation file from the source checkpoint (same
    /// history entries, digest fields and project; a new conversation id
    /// supplied by the caller). When @p messageId is non-empty the fork is
    /// anchored at that message: only its ancestor chain is retained and the
    /// derived checkpoint's leafId becomes that message. The source bytes are
    /// never rewritten; a missing/invalid source or branch anchor refuses the
    /// fork. The fork is a sibling conversation — restoring it starts a NEW
    /// session seeded with the shared history; the original continues
    /// independently.
    ConversationForkResult forkConversation( const QString &projectId,
                                             const QString &sourceConversationId,
                                             const QString &newConversationId,
                                             const QString &messageId = QString() ) const;

    /// sicnu.conversation-export/1 — @p markdown false yields the redacted
    /// JSON form; true yields Markdown rendered from the same document.
    /// Credential-like keys are redacted and machine-absolute paths are
    /// reduced to their basenames. Read-only; the caller chooses the
    /// destination (GOAL autonomy default 5).
    ConversationExportResult exportConversation( const QString &projectId,
                                                 const QString &conversationId,
                                                 bool markdown ) const;

  private:
    QString m_directory;
};

} // namespace sicnu::agent::runtime
