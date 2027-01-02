// autosave_writer.h — background publisher for the desktop autosave sidecar
// (ADR 0226, the follow-up track ADR 0224 ruling #12c reserved).
//
// The GUI thread owns QgsProject and serializes it into a staging file under
// QStandardPaths::TempLocation (QgsProject exposes no public document-
// without-file API: writeProject is a signal and the full assembly lives in
// the private writeProjectFile, so the staged bytes come from a plain
// QgsProject::write against fast local media). This class then, on a worker
// thread:
//   1. reads the staging bytes,
//   2. repairs the Paths/Absolute property entry inside the bytes back to
//      the project's ORIGINAL state (the staged write forced Absolute so
//      layer sources stay resolvable from anywhere; the entry itself must
//      not leak into the recovered project's future saves),
//   3. runs the crash-or-valid marker protocol: read the previous
//      sicnu.autosave/1 marker, invalidate it, publish the sidecar copy
//      through AutosaveStore's atomic write primitive (temp + fsync + rename;
//      the previous copy survives intact on any failure), publish the marker
//      LAST — the same ordering as the synchronous write, with the
//      no-marker window equal to the publish duration instead of
//      serialize+publish,
//   4. moves a staged attachments archive if one was produced beside the
//      staging file (faithful port: the sync write put it beside the target),
//   5. removes the staging files,
// and reports a typed result back on the GUI thread.
//
// Thread rules (audit surface — keep this list exact):
//   - the worker touches NO QgsProject / QWidget / QgsMapLayer / provider
//     object. Its inputs are plain bytes on disk and plain values in the
//     job struct; its outputs are sidecar files and a result struct.
//   - QDomDocument is used ONLY inside the worker (and the synchronous
//     fallback), on locally owned instances parsed from the staged bytes
//     (QDom classes are reentrant).
//   - completion is delivered by QMetaObject::invokeMethod on the window
//     (queued), so notifications, backoff and the interval clock stay on
//     the GUI thread.
//
// Publish serialization: the worker's publish stage and the UI-side
// clear/flush-timeout fallback share one std::mutex; a publish = {lock →
// copy (+attachments) publish → marker publish} so two writers can never
// interleave on one sidecar, and clearAutosaveSidecar clears under the same
// lock so nothing can publish after a clear.
#ifndef SICNU_APP_SESSION_AUTOSAVE_WRITER_H
#define SICNU_APP_SESSION_AUTOSAVE_WRITER_H

#include "session/autosave_store.h"

#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include <QByteArray>

class QObject;

namespace sicnu::app::session
{

/// Typed outcome of one publish (delivered on the GUI thread).
struct AutosavePublishResult
{
  enum class Status
  {
    Ok,           ///< copy (+ attachments) and marker published.
    CopyFailed,   ///< copy publish failed; the previous copy is untouched and
                  ///< the previous marker restored — the last good autosave
                  ///< stays recoverable.
    MarkerFailed, ///< copy published but the marker (or a staged attachments
                  ///< archive) failed; the sidecar reads Missing, never Ok
                  ///< with half-published content.
    Abandoned,    ///< flush/clear superseded this job; nothing was published
                  ///< and no notification/backoff charge applies.
  };
  Status status = Status::Abandoned;
  std::string error;          ///< CopyFailed / MarkerFailed only; typed cause.
  long long backgroundMs = 0; ///< worker-side duration (test delay included).
};

/// One publish job. All fields are plain values captured on the GUI thread
/// while the project object is still on it. The crash-or-valid marker
/// protocol (read previous → invalidate → copy → marker) runs entirely in
/// the publish stage, so a UI-side failure between staging and enqueue
/// never touches the sidecar.
struct AutosavePublishJob
{
  std::string projectPath;            ///< REAL project file path (sidecar paths derive from it).
  std::string stagingCopyPath;        ///< temp-dir staged project XML.
  std::string stagingAttachmentsPath; ///< empty = no attachments archive staged.
  std::string sidecarAttachmentsPath; ///< final attachments path (empty = none).
  bool hasOriginalAbsoluteEntry = false; ///< Paths/Absolute present before the staged write.
  std::string originalAbsoluteEntry;     ///< its value ("true"/"false").
  AutosaveSummary summary;            ///< marker payload (same content as the sync write).
};

/// Background sidecar publisher (ADR 0226). One job at a time; a second
/// request merges (the caller re-drives one more write after completion).
class AutosaveWriter
{
  public:
    AutosaveWriter() = default;
    /// Joins any in-flight worker: no publish STARTS after destruction
    /// begins (the destructor abandons first); a stage already running
    /// finishes under the join — the atomic primitive keeps it valid, never
    /// torn (review R2-P3-6).
    ~AutosaveWriter();

    AutosaveWriter( const AutosaveWriter & ) = delete;
    AutosaveWriter &operator=( const AutosaveWriter & ) = delete;

    /// TEST HOOK ONLY (GOAL default 2: zero production cost — one relaxed
    /// atomic load per job): delays the worker between the byte read and the
    /// publish. Never called outside tests.
    static void setWriteDelayForTesting( long long delayMs );
    /// TEST HOOK ONLY: number of sidecar-copy publishes started in this
    /// process (evidence for the in-flight-merge and flush-fallback gates).
    static long long publishCountForTesting();

    /// Starts the background publish of @p job. Returns false when a job is
    /// already in flight (the caller merges instead of queuing). @p receiver
    /// must outlive this writer (the window owns both).
    bool start( const AutosavePublishJob &job, QObject *receiver,
                std::function<void( const AutosavePublishJob &, const AutosavePublishResult & )> onComplete );

    /// True while a worker thread is running.
    bool busy() const;
    /// True while the in-flight job (if any) targets @p projectPath.
    bool busyForProject( const std::string &projectPath ) const;

    /// Waits up to @p timeoutMs for the in-flight job to finish. On timeout
    /// the job is marked abandoned: its publish stage observes that under
    /// the publish mutex and discards instead of publishing. True when idle
    /// on return. The queued completion callback still fires either way.
    /// SOFT bound (review R2-P2-2): wait_for re-acquires the publish mutex
    /// before returning, so the wait extends by whatever tail of an
    /// already-running publish stage still holds the mutex — the caller can
    /// block for timeoutMs + publish duration, never longer.
    bool waitForIdle( int timeoutMs );

    /// Lock guarding sidecar publishes AND clears. The close-flush timeout
    /// fallback holds it across its synchronous copy+marker writes so the
    /// abandoned worker's publish stage can never interleave, and
    /// clearAutosaveSidecar holds it across AutosaveStore::clearSidecar so
    /// nothing can publish after a clear.
    std::unique_lock<std::mutex> acquirePublishLock();

  private:
    void runJob();
    void joinFinishedWorker();

    mutable std::mutex m_mutex;
    std::condition_variable m_doneCv;
    std::thread m_thread;
    bool m_finished = true;
    bool m_abandoned = false;
    AutosavePublishJob m_job;
    QObject *m_receiver = nullptr;
    std::function<void( const AutosavePublishJob &, const AutosavePublishResult & )> m_onComplete;
};

} // namespace sicnu::app::session

#endif // SICNU_APP_SESSION_AUTOSAVE_WRITER_H
