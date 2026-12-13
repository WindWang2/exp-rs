#include "python_processing_provider_adapter.h"
#include "algorithm_engine.h"
#include "atomic_algorithm_registry.h"

namespace sicnu {

PythonProcessingProviderAdapter::PythonProcessingProviderAdapter( QString providerId,
                                                                  QString providerName )
  : m_providerId( std::move( providerId ) )
  , m_providerName( std::move( providerName ) )
{
}

QString PythonProcessingProviderAdapter::providerId() const
{
    return m_providerId;
}

QString PythonProcessingProviderAdapter::providerName() const
{
    return m_providerName;
}

ProviderResourceProfile PythonProcessingProviderAdapter::resourceProfile() const
{
    return ProviderResourceProfile::PythonWorkerProcess;
}

void PythonProcessingProviderAdapter::initialize()
{
    // No out-of-process worker is needed at provider-initialization time;
    // algorithms are registered as adapters and spawn execution resources on
    // demand. This hook intentionally remains a no-op.
}

void PythonProcessingProviderAdapter::discoverAlgorithms( AlgorithmEngine &engine )
{
    Q_UNUSED( engine ); // registration below is registry-backed; no engine state is retained
    for ( auto it = m_algorithms.begin(); it != m_algorithms.end(); ++it )
    {
        processing::AtomicAlgorithmRegistry::instance().registerAdapter( it.value() );
    }
}

void PythonProcessingProviderAdapter::addAlgorithm( processing::AtomicAlgorithmAdapterPtr algoAdapter )
{
    if ( !algoAdapter )
        return;

    const QString algoId = QString::fromStdString( algoAdapter->algorithmId() );
    m_algorithms.insert( algoId, algoAdapter );
    processing::AtomicAlgorithmRegistry::instance().registerAdapter( algoAdapter );
}

void PythonProcessingProviderAdapter::removeAlgorithm( const QString &algoId )
{
    m_algorithms.remove( algoId );
    processing::AtomicAlgorithmRegistry::instance().unregisterAdapter( algoId.toStdString() );
}

} // namespace sicnu
