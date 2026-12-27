// src/operators/framework/rs_atomic_provider.h — the injection seam between
// the operator layer and the processing framework's atomic-algorithm
// registry (arch-debt-layer2).
//
// Before this header, the operator init pushed a provider into
// processing/framework/atomic_algorithm_registry.h — an operators ->
// processing include, the direction WP C exists to end. The seam is
// declared here (operator vocabulary only: RSOperator) and IMPLEMENTED on
// the processing side (atomic_algorithm_registry.cpp implements
// setAtomicAlgorithmProvider by wrapping each RSOperator in its
// RsOperatorAdapter). The operator layer calls that implementation across
// the existing operators -> processing link edge; like every other free
// function of the processing DLL it is exported through
// WINDOWS_EXPORT_ALL_SYMBOLS (plain declaration, as for ensureGdalInit).
// Timing is unchanged: the provider is stored, not invoked, and the
// registry pulls it at initialize()/reset() exactly as before (#707: never
// invoke while a caller may hold the registry lock).
#pragma once

#include "operators/framework/rs_operator.h"

#include <functional>
#include <memory>
#include <vector>

namespace sicnu::operators
{

/// Callback the processing-side atomic-algorithm registry pulls at
/// initialize()/reset(): enumerate the operator layer's RS operators.
/// Must not re-enter the registry (the registry wraps each returned
/// operator itself).
using RsOperatorEnumerator = std::function<std::vector<std::unique_ptr<RSOperator>>()>;

/// Registers the enumeration provider. Safe to call from static init or
/// after startup; only stores the callback — population happens on the next
/// registry initialize()/reset().
void setAtomicAlgorithmProvider( RsOperatorEnumerator provider );

} // namespace sicnu::operators
