/***************************************************************************
 * va_source.cpp — bounded, cancellable VA payload delivery
 ***************************************************************************/
#include "va_source.h"

#include "widgets/rs_scan_pool.h"
#include "workbench/marshal_ui.h"

#include <QMetaType>

#include <memory>
#include <mutex>

namespace sicnu::app::va
{

namespace
{
struct Registration
{
    Registration() { qRegisterMetaType<VaData>( "sicnu::app::va::VaData" ); }
};
const Registration kRegistration;
} // namespace

struct VaDataSource::CompletionState
{
    std::mutex mutex;
    bool alive = true;
};

VaDataSource::VaDataSource( QObject *parent )
    : QObject( parent )
    , m_completionState( std::make_shared<CompletionState>() )
{
}

VaDataSource::~VaDataSource()
{
    // Close the completion gate before teardown begins. A worker already
    // inside marshalTo() finishes while this object is still alive; every
    // later worker observes alive=false and never invokeMethod()s on it.
    {
        const std::lock_guard<std::mutex> lock( m_completionState->mutex );
        m_completionState->alive = false;
    }
    cancel();
}

void VaDataSource::cancel()
{
    // Supersede the generation; the worker observes staleness on its next
    // poll and any queued completion is dropped by the generation check.
    RsScanPool::instance().cancel( m_generation.load( std::memory_order_relaxed ), this );
    RsScanPool::instance().nextGeneration( this );
    m_busy.store( false, std::memory_order_release );
}

void VaDataSource::request( ComputeFn fn )
{
    cancel();
    const quint64 generation = RsScanPool::instance().nextGeneration( this );
    m_generation.store( generation, std::memory_order_relaxed );
    m_busy.store( true, std::memory_order_release );
    emit loading();

    const auto stale = [this, generation]() {
        return RsScanPool::instance().isStale( generation, this );
    };

    // Pool thread: compute the bounded payload, then marshal the delivery.
    // The generation check drops results superseded while in flight. The raw
    // `this` in `stale` is only a RsScanPool owner key (never dereferenced).
    // marshalTo() runs only while the completion gate is held and alive, so
    // a job that outruns destruction cannot invokeMethod on a freed receiver
    // (VaCursorProbe). Qt drops the queued call if this object is destroyed
    // before delivery.
    VaDataSource *source = this;
    const std::shared_ptr<CompletionState> completionState = m_completionState;
    RsScanPool::instance().pool().start(
      [source, completionState, generation, fn = std::move( fn ), stale]() {
          try
          {
              VaData data = fn( stale );
              const std::lock_guard<std::mutex> completionLock( completionState->mutex );
              if ( !completionState->alive )
                  return;
              ui_callback::marshalTo(
                source, [source, generation, data = std::move( data )]() {
                    if ( RsScanPool::instance().isStale( generation, source ) )
                        return;
                    source->m_busy.store( false, std::memory_order_release );
                    emit source->ready( data );
                } );
          }
          catch ( const std::exception &e )
          {
              const QByteArray message = QString::fromUtf8( e.what() ).toUtf8();
              const std::lock_guard<std::mutex> completionLock( completionState->mutex );
              if ( !completionState->alive )
                  return;
              ui_callback::marshalTo( source, [source, generation, message]() {
                  if ( RsScanPool::instance().isStale( generation, source ) )
                      return;
                  source->m_busy.store( false, std::memory_order_release );
                  emit source->failed( QString::fromUtf8( message ) );
              } );
          }
      } );
}

} // namespace sicnu::app::va
