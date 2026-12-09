// src/operators/runtime/model_runtime.cpp
#include "operators/runtime/model_runtime.h"

#include "operators/framework/artifact_digest.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/runtime/http_provider.h"
#include "operators/runtime/nvml_inventory.h"
#include "operators/runtime/opencv_dnn_runtime.h"
#include "operators/runtime/onnxruntime_provider.h"
#include "operators/runtime/python_worker_provider.h"
#include "operators/runtime/tensorrt_provider.h"
#include "operators/runtime/openvino_provider.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QProcessEnvironment>

#include <opencv2/dnn.hpp>

#include <algorithm>
#include <atomic>
#include <limits>
#include <cctype>
#include <cstdlib>
#include <stdexcept>

namespace sicnu::operators::runtime {

namespace {

/// Digest fallback for ad-hoc (non-catalog) models whose ModelInfo carries no
/// precomputed contentDigest — the direct file path passed to rs:infer. Memo
/// is keyed on (path, size, mtime) and bounded: re-hashing is only a cost.
/// R30-T02 (WP04): entries also carry a bounded content-sample signature so
/// a same-length/same-mtime rewrite cannot keep serving the old digest.
struct DigestMemoEntry
{
  std::string path;
  unsigned long long sizeBytes = 0;
  qint64 mtimeMs = 0;
  std::string sampleSignature;
  std::string digest;
};

/// Bounded content probe for memo validation (WP04): SHA-256 over up to
/// three 64 KiB blocks — head, middle and tail of the file. Artifacts below
/// 192 KiB are fully covered; larger ones are verified at the sampled
/// offsets only (documented residual, see contentDigestFor). Returns "" when
/// the file cannot be read — the caller then treats the memo entry as stale.
std::string sampledContentSignature( const QString &path, unsigned long long sizeBytes )
{
  QFile file( path );
  if ( !file.open( QIODevice::ReadOnly ) )
    return std::string();
  constexpr unsigned long long kBlock = 64ULL * 1024ULL;
  QCryptographicHash hash( QCryptographicHash::Sha256 );
  if ( sizeBytes == 0 )
    return QString::fromLatin1( hash.result().toHex() ).toStdString(); // empty: stable signature
  const unsigned long long middle = sizeBytes > kBlock ? ( sizeBytes - kBlock ) / 2 : 0;
  const unsigned long long offsets[3] = { 0, middle,
                                          sizeBytes > kBlock ? sizeBytes - kBlock : 0 };
  for ( const unsigned long long offset : offsets )
  {
    if ( offset >= sizeBytes && sizeBytes > 0 )
      continue;
    if ( !file.seek( static_cast<qint64>( offset ) ) )
      return std::string();
    const QByteArray block = file.read( static_cast<qint64>( kBlock ) );
    if ( block.isEmpty() )
      return std::string();
    hash.addData( block );
  }
  return QString::fromLatin1( hash.result().toHex() ).toStdString();
}

std::mutex &digestMemoMutex()
{
  static std::mutex mutex;
  return mutex;
}

std::vector<DigestMemoEntry> &digestMemo()
{
  static std::vector<DigestMemoEntry> memo;
  return memo;
}

/// Content digest for session identity. Catalog models always carry one;
/// ad-hoc file references get it computed here (memoized per file state).
/// Returns "" when the artifact is not locally readable.
/// Content digest for session identity. Catalog models always carry one;
/// ad-hoc file references get it computed here (memoized per file state).
/// Returns "" when the artifact is not locally readable. Platform 9.0 (M7):
/// a model with a digest-bound package (aux files) keys its session on the
/// PACKAGE digest — changed ontology/config bytes never reuse a session
/// loaded for the previous package, exactly like changed weights.
std::string contentDigestFor( const ModelInfo &model )
{
  if ( !model.contentDigest.empty() )
  {
    if ( model.packageDigest.empty() )
      return model.contentDigest;
    return model.contentDigest + "|pkg:" + model.packageDigest;
  }
  if ( model.resolvedArtifactPath.empty() )
    return std::string();

  const QString path = QString::fromStdString( model.resolvedArtifactPath );
  const QFileInfo info( path );
  if ( !info.exists() || !info.isFile() )
    return std::string();
  const unsigned long long sizeBytes = static_cast<unsigned long long>( info.size() );
  const qint64 mtimeMs = info.lastModified().toMSecsSinceEpoch();

  {
    // Memo hit path is lock-scoped; the hash itself (potentially GBs) runs
    // OUTSIDE the mutex so concurrent acquires of other models never wait
    // behind a first hash.
    // R30-T02 (WP04, R1-7): a (path, size, mtime) match alone cannot prove
    // the bytes are unchanged — an in-place rewrite of the SAME length
    // followed by an mtime restore would serve a stale digest and with it a
    // stale session. Before trusting a memo entry, verify a bounded content
    // sample (head/middle/tail blocks; artifacts below the sample size are
    // fully covered). Three phases keep the memo mutex free of file I/O:
    // (1) find the candidate under the lock, (2) probe OUTSIDE, (3) re-verify
    // under the lock. A memo hit requires BOTH signatures non-empty and
    // equal — a failed probe ("") never trusts the entry (worst case it
    // rehashes; it never serves stale bytes). Residual, documented bound: a
    // deliberate rewrite confined to the UNSAMPLED middle bytes of a
    // >192 KiB artifact with size and mtime restored can still evade it;
    // no (size, mtime)-keyed memo can do better without rehashing every
    // acquire.
    bool candidate = false;
    {
      std::lock_guard<std::mutex> lock( digestMemoMutex() );
      for ( const DigestMemoEntry &entry : digestMemo() )
        if ( entry.path == model.resolvedArtifactPath && entry.sizeBytes == sizeBytes
             && entry.mtimeMs == mtimeMs )
        {
          candidate = true;
          break;
        }
    }
    if ( candidate )
    {
      const std::string sample = sampledContentSignature( path, sizeBytes );
      std::lock_guard<std::mutex> lock( digestMemoMutex() );
      auto &memo = digestMemo();
      for ( auto it = memo.begin(); it != memo.end(); ++it )
      {
        if ( it->path != model.resolvedArtifactPath || it->sizeBytes != sizeBytes
             || it->mtimeMs != mtimeMs )
          continue;
        if ( !sample.empty() && !it->sampleSignature.empty() && sample == it->sampleSignature )
          return it->digest;
        // Sampled bytes differ (or the probe could not read): the entry is
        // not trustworthy — drop it and fall through to a full rehash.
        memo.erase( it );
        break;
      }
    }
  }
  // R31-T01 WP16: the digest and the sample are separate reads, so a
  // same-state rewrite (size and mtime restored) landing between them could
  // cache a digest computed from one snapshot under a sample read from
  // another — and every later probe would then trust that mixed pair. Probe
  // BEFORE the hash as well as after and cache only when both probes agree:
  // a straddling rewrite costs one uncached acquire, never a mixed entry.
  const std::string sampleBefore = sampledContentSignature( path, sizeBytes );
  const std::string digest = sicnu::operators::artifactSha256Hex( model.resolvedArtifactPath );
  if ( digest.empty() )
    return std::string(); // unreadable artifact — caller falls back
  // R2-F3: the full hash and the sample are two reads; a same-state rewrite
  // landing between them could store digest(bytes-1) under sample(bytes-2)
  // and every later probe would keep trusting it. Re-stat: if the file state
  // moved, return the digest WITHOUT caching — a stale entry is never
  // created, the next acquire re-evaluates.
  {
    const QFileInfo recheck( path );
    if ( !recheck.exists() || !recheck.isFile()
         || static_cast<unsigned long long>( recheck.size() ) != sizeBytes
         || recheck.lastModified().toMSecsSinceEpoch() != mtimeMs )
      return digest;
  }
  const std::string sample = sampledContentSignature( path, sizeBytes );
  if ( sample.empty() || sample != sampleBefore )
    return digest; // torn probe pair (or unreadable): never cache a mixed entry
  {
    std::lock_guard<std::mutex> lock( digestMemoMutex() );
    auto &memo = digestMemo();
    // Re-check: another thread may have hashed the same state meanwhile.
    for ( auto it = memo.begin(); it != memo.end(); ++it )
    {
      if ( it->path == model.resolvedArtifactPath && it->sizeBytes == sizeBytes
           && it->mtimeMs == mtimeMs )
      {
        // R31-T01 WP16: another thread's entry for the same file state must
        // NOT be half-adopted. Storing THIS call's sample while returning
        // THAT call's digest (the previous behaviour) produced a mixed
        // entry: a later probe matched the fresh sample and trusted a digest
        // that never described those bytes — a stale session identity served
        // for as long as the sample stayed put. Replace the entry wholesale
        // with this call's self-consistent pair and return THIS call's
        // digest, the one this call's re-stat-gated hash produced.
        it->sampleSignature = sample;
        it->digest = digest;
        return digest;
      }
    }
    if ( memo.size() > 64 )
      memo.clear();
    memo.push_back(
      DigestMemoEntry{ model.resolvedArtifactPath, sizeBytes, mtimeMs, sample, digest } );
  }
  return digest;
}

/// Best-effort identity when the artifact bytes are not locally readable
/// (fake providers, virtual/plugin references). Distinguishes different
/// file states but not a same-state byte swap — no real provider can load
/// unreadable bytes, so no stale-content session can be served.
std::string identityFallbackFor( const ModelInfo &model )
{
  if ( model.resolvedArtifactPath.empty() )
    return "no-artifact";
  const QFileInfo info( QString::fromStdString( model.resolvedArtifactPath ) );
  return model.resolvedArtifactPath + "@" + std::to_string( static_cast<unsigned long long>( info.size() ) )
           + "@" + std::to_string( info.lastModified().toMSecsSinceEpoch() );
}

} // namespace


// --- Platform 7.0: default named-tensor bridge ------------------------------
// Bridges through the historical cv::Mat surface with an exact-dtype policy:
// the bridge carries exactly what infer/inferMulti always carried (rank-4
// float32 semantics through the engines), refuses everything else loudly,
// and providers override inferNamed for true N-D support.
std::vector<NamedTensor> IModelRuntime::inferNamed( const std::vector<NamedTensor> &inputs,
                                                    const std::vector<std::string> &outputNames )
{
  ( void )outputNames; // the historical transport cannot select specific heads
  if ( inputs.empty() )
    throw std::runtime_error( "inferNamed needs at least one input tensor" );

  auto toRankedBlob = []( const NamedTensor &nt ) {
    cv::Mat mat;
    try
    {
      mat = nt.second.toMat();
    }
    catch ( const std::exception &e )
    {
      throw std::runtime_error( std::string( "input '" ) + ( nt.first.empty() ? "<default>" : nt.first )
                                + "' cannot cross the named-tensor bridge: " + e.what() );
    }
    if ( mat.dims != 4 )
      throw std::runtime_error( "input '" + ( nt.first.empty() ? std::string( "<default>" ) : nt.first )
                                + "' has rank " + std::to_string( mat.dims )
                                + "; the default named-tensor bridge carries exactly rank-4 tensors "
                                  "(this provider does not declare N-D support)" );
    return mat;
  };

  if ( inputs.size() == 1 )
  {
    const cv::Mat out = infer( toRankedBlob( inputs.front() ) );
    return { NamedTensor{ std::string(), TensorBlob::fromMat( out ) } };
  }

  std::vector<NamedBlob> blobs;
  blobs.reserve( inputs.size() );
  for ( const NamedTensor &nt : inputs )
    blobs.push_back( NamedBlob{ nt.first, toRankedBlob( nt ) } );
  std::vector<cv::Mat> outs = inferMulti( blobs );
  std::vector<NamedTensor> named;
  named.reserve( outs.size() );
  for ( const cv::Mat &m : outs )
    named.push_back( NamedTensor{ std::string(), TensorBlob::fromMat( m ) } );
  return named;
}


ModelHardwareCapabilities ModelHardwareCapabilities::detect()
{
  ModelHardwareCapabilities caps;

  // Honest backend probe: OpenCV enumerates the (backend, target) pairs its
  // build actually supports. CUDA appears only in CUDA-enabled builds.
  try
  {
    const auto backends = cv::dnn::getAvailableBackends();
    for ( const auto &[backend, target] : backends )
    {
      if ( backend == cv::dnn::DNN_BACKEND_CUDA && target == cv::dnn::DNN_TARGET_CUDA )
        caps.cudaAvailable = true;
      if ( target == cv::dnn::DNN_TARGET_OPENCL )
        caps.openclAvailable = true;
    }
  }
  catch ( const cv::Exception & )
  {
    // Enumeration is best-effort; absence of a backend is not an error.
  }
  // cv::dnn exposes no device enumeration: an OpenCV CUDA build addresses
  // exactly one device through this backend. Direct-CUDA runtimes get their
  // REAL device truth from the NVML probe below.
  caps.cudaDeviceCount = caps.cudaAvailable ? 1 : 0;

  // Platform 9.0 real driver probe: NVML reports actual devices, names,
  // total AND free VRAM (fresh per call — the acquire path intentionally
  // re-detects so admission sees live pressure). Failure degrades honestly.
  const NvidiaInventory nvidia = NvidiaInventory::probe();
  if ( nvidia.available && !nvidia.devices.empty() )
  {
    caps.cudaRuntimeAvailable = true;
    caps.cudaDeviceCount = std::max( caps.cudaDeviceCount,
                                     static_cast<int>( nvidia.devices.size() ) );
    caps.deviceNames.resize( nvidia.devices.size() );
    caps.deviceTotalVramMb.resize( nvidia.devices.size(), 0 );
    caps.deviceFreeVramMb.resize( nvidia.devices.size(), -1 );
    for ( const NvidiaDeviceInfo &device : nvidia.devices )
    {
      if ( device.index < 0
           || device.index >= static_cast<int>( nvidia.devices.size() ) )
        continue;
      caps.deviceNames[static_cast<std::size_t>( device.index )] = device.name;
      caps.deviceTotalVramMb[static_cast<std::size_t>( device.index )] = device.totalVramMb;
      caps.deviceFreeVramMb[static_cast<std::size_t>( device.index )] = device.freeVramMb;
    }
  }

  // Explicit overrides (tests and constrained deployments). SICNU_MODEL_GPU
  // forces BOTH cuda gates — it simulates (or hides) a GPU host as a whole.
  const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  const QString gpu = env.value( QStringLiteral( "SICNU_MODEL_GPU" ) );
  if ( gpu == QStringLiteral( "1" ) || gpu.compare( QStringLiteral( "true" ), Qt::CaseInsensitive ) == 0 )
  {
    caps.cudaAvailable = true;
    caps.cudaRuntimeAvailable = true;
  }
  else if ( gpu == QStringLiteral( "0" ) || gpu.compare( QStringLiteral( "false" ), Qt::CaseInsensitive ) == 0 )
  {
    caps.cudaAvailable = false;
    caps.cudaRuntimeAvailable = false;
  }
  bool vramOk = false;
  const int vramMb = env.value( QStringLiteral( "SICNU_MODEL_VRAM_MB" ) ).toInt( &vramOk );
  if ( vramOk && vramMb > 0 )
    caps.vramBudgetMb = vramMb;
  bool devicesOk = false;
  int devices = env.value( QStringLiteral( "SICNU_MODEL_CUDA_DEVICES" ) ).toInt( &devicesOk );
  if ( devicesOk && devices >= 0 )
  {
    // R15-C C04 (F5): the count is bounded — DeviceInventory::fromHardware
    // materializes one entry per index, so an absurd override (a mistyped or
    // hostile 2000000000) used to attempt a ~2e9-entry vector (100+ GB)
    // and kill the process instead of degrading. The ceiling matches the
    // widest addressable backend (ORT: 63) plus the always-present device 0.
    constexpr int kMaxDeclaredCudaDevices = 64;
    if ( devices > kMaxDeclaredCudaDevices )
      devices = kMaxDeclaredCudaDevices;
    // Keep the per-device inventory entries that survive the resize — a
    // shrunken list drops tail devices, a grown list extends with unknowns.
    const std::size_t newSize = static_cast<std::size_t>( devices );
    caps.deviceNames.resize( newSize );
    caps.deviceTotalVramMb.resize( newSize, 0 );
    caps.deviceFreeVramMb.resize( newSize, -1 );
    caps.cudaDeviceCount = devices;
  }
  const QString freeCsv = env.value( QStringLiteral( "SICNU_MODEL_VRAM_FREE_MB" ) );
  if ( !freeCsv.isEmpty() )
  {
    const QStringList parts = freeCsv.split( ',' );
    // Grow-only resize: a CSV SHORTER than the probed inventory must not
    // shrink the vectors — the plain resize used to truncate away the
    // NVML-probed totals/names of every tail device (the bounds-checked CSV
    // loop below only writes the listed indexes, so nothing was restored).
    if ( static_cast<std::size_t>( parts.size() ) > caps.deviceFreeVramMb.size() )
    {
      caps.deviceFreeVramMb.resize( parts.size(), -1 );
      caps.deviceNames.resize( parts.size() );
      caps.deviceTotalVramMb.resize( parts.size(), 0 );
    }
    for ( int i = 0; i < parts.size() && i < caps.deviceFreeVramMb.size(); ++i )
    {
      bool ok = false;
      const int freeMb = parts[i].trimmed().toInt( &ok );
      caps.deviceFreeVramMb[static_cast<std::size_t>( i )] = ok && freeMb >= 0 ? freeMb : -1;
    }
    caps.cudaDeviceCount =
      std::max( caps.cudaDeviceCount, static_cast<int>( parts.size() ) );
    // R15-C C04 (F6): keep every per-device vector at least as long as the
    // declared device count. A CSV shorter than SICNU_MODEL_CUDA_DEVICES
    // used to leave the tail devices with silently dropped capacity/name/
    // free data (bounds-checked, so no OOB — but the probed NVML totals
    // for those devices vanished from the inventory).
    const std::size_t declared = static_cast<std::size_t>( caps.cudaDeviceCount );
    caps.deviceFreeVramMb.resize( declared, -1 );
    caps.deviceNames.resize( declared );
    caps.deviceTotalVramMb.resize( declared, 0 );
  }

  // Consistency: an OpenCV-CUDA claim implies at least one device; a real
  // driver implies at least one device; with NEITHER cuda path there is
  // nothing addressable — even if a stale override said otherwise.
  if ( caps.cudaAvailable && caps.cudaDeviceCount < 1 )
    caps.cudaDeviceCount = 1;
  if ( caps.cudaRuntimeAvailable && caps.cudaDeviceCount < 1 )
    caps.cudaDeviceCount = 1;
  if ( !caps.cudaAvailable && !caps.cudaRuntimeAvailable )
    caps.cudaDeviceCount = 0;

  return caps;
}

bool RequestedDevice::parse( const std::string &token, RequestedDevice *out )
{
  std::string t;
  t.reserve( token.size() );
  for ( char c : token )
    t.push_back( static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) ) );
  if ( out )
    *out = RequestedDevice{};
  if ( t.empty() || t == "auto" )
    return true; // default-constructed = Auto
  if ( t == "cpu" )
  {
    if ( out )
      *out = RequestedDevice::cpu();
    return true;
  }
  if ( t == "cuda" )
  {
    if ( out )
      *out = RequestedDevice::cuda( 0 );
    return true;
  }
  if ( t.rfind( "cuda:", 0 ) == 0 )
  {
    const std::string indexPart = t.substr( 5 );
    if ( indexPart.empty() )
      return false;
    for ( char c : indexPart )
    {
      if ( !std::isdigit( static_cast<unsigned char>( c ) ) )
        return false;
    }
    const long index = std::strtol( indexPart.c_str(), nullptr, 10 );
    if ( index < 0 || index > 63 )
      return false;
    if ( out )
      *out = RequestedDevice::cuda( static_cast<int>( index ) );
    return true;
  }
  return false;
}

std::string RequestedDevice::toString() const
{
  switch ( kind )
  {
    case Kind::Cpu:
      return "cpu";
    case Kind::Cuda:
      return "cuda:" + std::to_string( cudaIndex );
    case Kind::Auto:
      break;
  }
  return "auto";
}

bool resolveDevice( const RequestedDevice &request,
                    const ModelHardwareCapabilities &hw,
                    bool modelWantsGpu, int estimatedVramMb,
                    int maxAddressableCudaIndex, bool allowCpuFallback,
                    ResolvedDevice *out, std::string *why,
                    RuntimeRefusalKind *refusalKind )
{
  return resolveDevice( request, hw, modelWantsGpu, estimatedVramMb, maxAddressableCudaIndex,
                        allowCpuFallback, {}, out, why, refusalKind );
}

bool resolveDevice( const RequestedDevice &request,
                    const ModelHardwareCapabilities &hw,
                    bool modelWantsGpu, int estimatedVramMb,
                    int maxAddressableCudaIndex, bool allowCpuFallback,
                    const std::vector<int> &freeVramMbByIndex,
                    ResolvedDevice *out, std::string *why,
                    RuntimeRefusalKind *refusalKind )
{
  return resolveDevice( request, hw, modelWantsGpu, estimatedVramMb, maxAddressableCudaIndex,
                        allowCpuFallback, freeVramMbByIndex, DevicePlacementPolicy::LowestFitting,
                        out, why, refusalKind );
}

bool resolveDevice( const RequestedDevice &request,
                    const ModelHardwareCapabilities &hw,
                    bool modelWantsGpu, int estimatedVramMb,
                    int maxAddressableCudaIndex, bool allowCpuFallback,
                    const std::vector<int> &freeVramMbByIndex,
                    DevicePlacementPolicy policy,
                    ResolvedDevice *out, std::string *why,
                    RuntimeRefusalKind *refusalKind )
{
  const auto fitsBudget = [ & ]() {
    return hw.vramBudgetMb <= 0 || estimatedVramMb <= hw.vramBudgetMb;
  };
  // Ledger fit: negative free = unenforced (no constraint); a positive
  // capacity requires the estimate to fit the FREE value.
  const auto freeOnDevice = [ & ]( int index ) -> int {
    return index >= 0 && index < static_cast<int>( freeVramMbByIndex.size() )
             ? freeVramMbByIndex[static_cast<std::size_t>( index )]
             : -1;
  };
  const auto fitsLedger = [ & ]( int index ) {
    const int freeMb = freeOnDevice( index );
    return freeMb < 0 || estimatedVramMb <= freeMb;
  };
  const auto cudaAvailable = [&]( int index ) {
    return hw.cudaAvailable && index >= 0 && index < hw.cudaDeviceCount
           && index <= maxAddressableCudaIndex;
  };
  const auto answer = [ &out ]( ResolvedDevice device ) {
    if ( out )
      *out = device;
    return true;
  };
  // R29-T01 (WP06): every refusal carries its typed kind alongside the
  // (unchanged) human-readable text.
  const auto refuse = [ & ]( const std::string &reason, RuntimeRefusalKind kind ) {
    if ( why )
      *why = reason;
    if ( refusalKind )
      *refusalKind = kind;
    return false;
  };

  ResolvedDevice cpu;
  cpu.gpu = false;

  switch ( request.kind )
  {
    case RequestedDevice::Kind::Cpu:
      return answer( cpu );
    case RequestedDevice::Kind::Cuda:
    {
      // A model that prefers CPU never lands on a GPU: the manifest's GPU
      // flag expresses where the weights were designed to run, and an
      // explicit cuda request for a CPU-only model is a configuration error
      // that must fail loudly (silently running on CPU would mislead).
      if ( !modelWantsGpu )
        return refuse( "model is not GPU-capable (manifest runtime.gpu is false)",
                       RuntimeRefusalKind::DeviceRequestInvalid );
      if ( !hw.cudaAvailable )
        return refuse( "CUDA is unavailable on this host", RuntimeRefusalKind::GpuUnavailable );
      if ( !cudaAvailable( request.cudaIndex ) )
        return refuse( "cuda:" + std::to_string( request.cudaIndex )
                       + " is not addressable by this backend/host (addressable indices: 0.."
                         + std::to_string( std::min( hw.cudaDeviceCount - 1, maxAddressableCudaIndex ) )
                         + ")",
                       RuntimeRefusalKind::DeviceNotAddressable );
      if ( fitsBudget() && fitsLedger( request.cudaIndex ) )
      {
        ResolvedDevice device;
        device.gpu = true;
        device.cudaIndex = request.cudaIndex;
        return answer( device );
      }
      if ( allowCpuFallback )
        return answer( cpu ); // documented demotion: over-budget, fallback allowed
      return refuse( "model needs " + std::to_string( estimatedVramMb )
                     + " MiB VRAM but the budget is " + std::to_string( hw.vramBudgetMb )
                     + " MiB and cpu_fallback is disabled",
                     RuntimeRefusalKind::ResourceBudget );
    }
    case RequestedDevice::Kind::Auto:
    {
      // Deterministic multi-device selection (Platform 7.0): auto is NOT a
      // trivial cuda:0 — it picks the LOWEST addressable index that fits both
      // the global budget and the planner ledger's free VRAM, else cpu (or a
      // typed refusal when the model forbids fallback). Equal inputs always
      // yield equal outputs. Platform 8.0 WP-B: under LeastLoaded the choice
      // among FITTING devices falls to the largest free VRAM (ties → lowest
      // index), spreading concurrent sessions across cards.
      if ( modelWantsGpu && hw.cudaAvailable )
      {
        const int maxIndex = std::min( hw.cudaDeviceCount - 1, maxAddressableCudaIndex );
        int chosen = -1;
        // INT_MIN start: the first fitting index always seeds the choice, so
        // unknown-free devices (−1) keep a deterministic lowest-index order
        // and known-free devices win by their actual free VRAM.
        int chosenFree = std::numeric_limits<int>::min();
        for ( int index = 0; index <= maxIndex; ++index )
        {
          if ( !( fitsBudget() && fitsLedger( index ) ) )
            continue;
          if ( policy == DevicePlacementPolicy::LowestFitting )
          {
            chosen = index;
            break;
          }
          const int freeMb = freeOnDevice( index );
          if ( freeMb > chosenFree )
          {
            chosenFree = freeMb;
            chosen = index;
          }
        }
        if ( chosen >= 0 )
        {
          ResolvedDevice device;
          device.gpu = true;
          device.cudaIndex = chosen;
          return answer( device );
        }
      }
      if ( modelWantsGpu && !allowCpuFallback )
      {
        // R29-T01 (WP06): the shared spelling covered two different
        // conditions — no usable CUDA at all (a hardware-availability
        // failure) versus devices present but none fitting the budget (a
        // host-capacity failure). The typed kind separates them; the
        // message text is unchanged.
        return refuse( "no fitting CUDA device and cpu_fallback is disabled",
                       hw.cudaAvailable ? RuntimeRefusalKind::ResourceBudget
                                        : RuntimeRefusalKind::GpuUnavailable );
      }
      return answer( cpu );
    }
  }
  return answer( cpu );
}

InferenceFailureKind classifyInferenceError( const std::string &message )
{
  std::string lower;
  lower.reserve( message.size() );
  for ( char c : message )
    lower.push_back( static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) ) );

  auto contains = [ &lower ]( const char *needle ) {
    return lower.find( needle ) != std::string::npos;
  };

  if ( contains( "cancel" ) )
    return InferenceFailureKind::Canceled;
  // R24-B: MSVC's std::bad_alloc::what() is "bad allocation" (none of the
  // libstdc++ spellings below match it), so a host-side OOM while packing
  // blobs classified as Unknown on Windows and the tile engine's OOM ladder
  // rethrew instead of degrading to tile-by-tile retries — platform-
  // dependent behavior of a platform-independent ladder.
  if ( contains( "out of memory" ) || contains( "bad_alloc" )
       || contains( "bad allocation" ) || contains( "cuda_error_out_of_memory" )
       || contains( "cudamalloc" ) || contains( "alloc failed" )
       || contains( "allocation failure" ) )
    return InferenceFailureKind::OutOfMemory;
  // Platform 9.0 taxonomy: a provider that hit its time budget is a Timeout
  // (LIVE but unresponsive), classified before the crash patterns — "timed
  // out or exited" messages describe the timeout, the exit note is a side
  // observation. Deterministic: order matters, never both.
  if ( contains( "timed out" ) || contains( "timed-out" ) || contains( "time budget exceeded" ) )
    return InferenceFailureKind::Timeout;
  // Platform 7.0 taxonomy: external-provider death beats shape/corrupt checks
  // — a worker that died mid-run must not read as a model or tensor problem.
  // A worker that never completed its ready handshake is the same family: the
  // provider channel failed before any model work happened (it used to fall
  // through to Unknown).
  if ( contains( "worker exited" ) || contains( "worker crashed" ) || contains( "provider crashed" )
       || contains( "terminated unexpectedly" ) || contains( "connection refused" )
       || contains( "connection reset" ) || contains( "broken pipe" )
       || contains( "no response from provider" )
       || contains( "handshake failed" )
       || contains( "provider error" ) )
    return InferenceFailureKind::ProviderCrash;
  if ( contains( "not addressable" ) || contains( "device unavailable" )
       || contains( "cuda is unavailable" ) || contains( "cannot honor device" )
       || contains( "device request" )
       // Platform 9.0 CUDA-stack realities (real-GPU-lane evidence):
       // the provider library could not register, or the GPU stack is
       // incomplete at run time (cuDNN absent), or the driver/hardware
       // raised a non-OOM CUDA error. All are device-availability
       // failures — never misclassified as model or tensor problems.
       || contains( "cudaexecutionprovider" ) || contains( "cudnn is unavailable" )
       || contains( "cuda_error" ) || contains( "cuda failure" )
       || contains( "no cuda-capable device" ) )
    return InferenceFailureKind::DeviceUnavailable;
  if ( contains( "schema" ) || contains( "contract" ) || contains( "manifest" )
       || contains( "not part of" ) || contains( "does not declare" )
       || contains( "no runtime provider available" ) || contains( "wire protocol" ) || contains( "matches no graph" )
       // R15-C C05 (B4): a DTYPE refusal is a contract the runtime cannot
       // honor (the provider declares input_dtypes and the caller fed
       // something else). The opencv/ORT spellings used to fall through to
       // Unknown, so one user mistake produced three ErrorCodes across
       // providers (Unknown / InvalidInputData / InvalidInputData-with-
       // ShapeMismatch) and the recovery hint keyed off the wrong class.
       || contains( "input_dtypes" ) || contains( "float16 transport refused" ) )
    return InferenceFailureKind::IncompatibleSchema;
  if ( contains( "not loaded" ) )
    return InferenceFailureKind::NotLoaded;
  if ( contains( "shape" ) || contains( "dimension" ) || contains( "size mismatch" )
       || contains( "wrong input" ) || contains( "channels" )
       // R15-C C05 (B4): the remaining provider spellings of the same user
       // error — a fed tensor that does not fit the graph's declared input
       // (TensorRT "fed blob size does not match the ... input binding",
       // ONNX Runtime "rank N exceeds this provider's maximum rank", the
       // rank-4 NCHW fast-path refusals "must be a 4-D NCHW blob" / "must be
       // 4-D CV_32F NCHW"). Normalized onto ShapeMismatch so every backend
       // projects the same ErrorCode for one mistake. The patterns are the
       // FED-BLOB spellings: "size does not match" (not the bare "does not
       // match" — a load-time "engine/plan file does not match this TensorRT
       // build" is a different failure class) and the "must be ... nchw"
       // pair (not a bare "nchw" — the rank-4 OUTPUT refusal "is not 4-D
       // NCHW" is a different failure class).
       || contains( "size does not match" ) || contains( "input binding" )
       || contains( "maximum rank" )
       || ( contains( "must be" ) && contains( "nchw" ) ) )
    return InferenceFailureKind::ShapeMismatch;
  // Platform 7.0: a forward that RAN but produced an unusable output is an
  // output-validity failure, not an unknown crash.
  if ( contains( "output invalid" ) || contains( "invalid output" ) || contains( "empty output" )
       || contains( "no usable output" ) || contains( "output head" ) )
    return InferenceFailureKind::OutputInvalid;
  if ( contains( "failed to load" ) || contains( "parse" ) || contains( "protobuf" )
       || contains( "proto:" ) || contains( "corrupt" ) )
    return InferenceFailureKind::CorruptModel;
  return InferenceFailureKind::Unknown;
}

ErrorCode errorCodeForInferenceFailure( InferenceFailureKind kind )
{
  switch ( kind )
  {
    case InferenceFailureKind::OutOfMemory:
    case InferenceFailureKind::CorruptModel:
    case InferenceFailureKind::OutputInvalid:
      return ErrorCode::ComputationError;
    case InferenceFailureKind::Canceled:
      return ErrorCode::Cancelled;
    case InferenceFailureKind::ShapeMismatch:
      return ErrorCode::InvalidInputData;
    case InferenceFailureKind::NotLoaded:
      return ErrorCode::NotInitialized;
    case InferenceFailureKind::IncompatibleSchema:
      return ErrorCode::InvalidInputData;
    case InferenceFailureKind::DeviceUnavailable:
      return ErrorCode::DeviceUnavailable;
    case InferenceFailureKind::ProviderCrash:
      return ErrorCode::RuntimeProviderFailed;
    case InferenceFailureKind::Timeout:
      return ErrorCode::ExternalProcessTimeout;
    case InferenceFailureKind::Unknown:
      break;
  }
  return ErrorCode::Unknown;
}

namespace {

/// Single-framework runtime readiness (the historical contract). The public
/// evaluateRuntimeReadiness wraps this with the provider fallback chain.
/// R29-T01 (WP06): the refusal kind accompanies the state so consumers can
/// classify the failure without string matching.
ModelReadiness evaluateRuntimeReadinessForFramework( const ModelInfo &model,
                                                     const ModelHardwareCapabilities &hw,
                                                     const std::string &framework,
                                                     std::string *reason,
                                                     RuntimeRefusalKind *refusalKind = nullptr )
{
  auto fail = [reason, refusalKind]( ModelReadiness state, const std::string &why,
                                     RuntimeRefusalKind kind ) {
    if ( reason )
      *reason = why;
    if ( refusalKind )
      *refusalKind = kind;
    return state;
  };

  if ( !ModelRuntimeRegistry::instance().hasProvider( framework ) )
  {
    // R15-C C16 (B2): compose the provider's own recovery text onto the
    // generic verdict — a host without CUDA/ORT/OpenVINO/TRT must tell the
    // user what to install or which framework to switch to.
    std::string why = "no runtime provider available for framework '" + framework + "' in this build";
    const std::string hint = ModelRuntimeRegistry::instance().unavailableReason( framework );
    if ( !hint.empty() )
      why += " — " + hint;
    return fail( ModelReadiness::UnsupportedRuntime, why, RuntimeRefusalKind::ProviderMissing );
  }

  // Platform 4.0: an explicit runtime.device token is evaluated through the
  // same deterministic resolution acquire uses, so readiness and execution
  // can never disagree about device feasibility. Legacy manifests (no token)
  // keep the historical gpu && !cpu_fallback check.
  //
  // Platform 9.0: DIRECT-CUDA runtimes (onnxruntime — the only provider with
  // a multi-device maxAddressableCudaIndex) resolve against the REAL driver
  // probe (hw.cudaRuntimeAvailable), not the OpenCV-CUDA backend claim; the
  // same effective view acquire uses. Readiness and execution stay one truth.
  ModelHardwareCapabilities effectiveHw = hw;
  if ( const auto traits = ModelRuntimeRegistry::instance().providerTraits( framework );
       traits && traits->maxAddressableCudaIndex > 0 && hw.cudaRuntimeAvailable )
    effectiveHw.cudaAvailable = true;

  if ( model.runtime.device.empty() )
  {
    if ( model.runtime.gpu && !model.runtime.cpuFallback )
    {
      if ( !effectiveHw.cudaAvailable )
        return fail( ModelReadiness::IncompatibleHardware,
                     "model requires GPU execution but CUDA is unavailable and CPU fallback is disabled",
                     RuntimeRefusalKind::GpuUnavailable );
      if ( effectiveHw.vramBudgetMb > 0 && model.runtime.estimatedVramMb > effectiveHw.vramBudgetMb )
        return fail( ModelReadiness::IncompatibleHardware,
                     "model requires " + std::to_string( model.runtime.estimatedVramMb )
                       + " MiB VRAM but the host budget is "
                       + std::to_string( effectiveHw.vramBudgetMb ) + " MiB",
                     RuntimeRefusalKind::ResourceBudget );
    }
    return ModelReadiness::Ready;
  }

  RequestedDevice request;
  if ( !RequestedDevice::parse( model.runtime.device, &request ) )
    return fail( ModelReadiness::InvalidManifest,
                 "runtime.device '" + model.runtime.device
                   + "' is not parsable (supported: cpu, cuda, cuda:N, auto)",
                 RuntimeRefusalKind::DeviceRequestInvalid );
  int maxCudaIndex = 0;
  if ( const auto traits = ModelRuntimeRegistry::instance().providerTraits( framework ) )
    maxCudaIndex = traits->maxAddressableCudaIndex;
  ResolvedDevice resolved;
  std::string why;
  RuntimeRefusalKind deviceRefusal = RuntimeRefusalKind::None;
  if ( !resolveDevice( request, effectiveHw, model.runtime.gpu, model.runtime.estimatedVramMb,
                       maxCudaIndex, model.runtime.cpuFallback, &resolved, &why,
                       &deviceRefusal ) )
    return fail( ModelReadiness::IncompatibleHardware,
                 "device '" + model.runtime.device + "' cannot execute this model: " + why,
                 deviceRefusal );
  return ModelReadiness::Ready;
}
} // namespace

RuntimeReadinessVerdict evaluateRuntimeReadinessTyped( const ModelInfo &model,
                                                       const ModelHardwareCapabilities &hw )
{
  // Provider strategy: a model with a declared fallback chain is
  // runtime-ready when ANY candidate is (acquire walks the same order and
  // reports every attempt). Without a chain, the historical single-framework
  // verdict is verbatim.
  std::vector<std::string> chain;
  chain.push_back( model.framework );
  for ( const std::string &fallback : model.runtime.frameworkFallback )
    chain.push_back( fallback );

  RuntimeReadinessVerdict verdict;
  for ( std::size_t i = 0; i < chain.size(); ++i )
  {
    RuntimeCandidateVerdict candidate;
    candidate.framework = chain[i];
    candidate.readiness = evaluateRuntimeReadinessForFramework( model, hw, chain[i],
                                                                &candidate.reason,
                                                                &candidate.refusal );
    if ( candidate.readiness == ModelReadiness::Ready )
    {
      verdict.readiness = ModelReadiness::Ready;
      verdict.refusal = RuntimeRefusalKind::None;
      verdict.reason.clear();
      verdict.candidates.push_back( std::move( candidate ) );
      return verdict;
    }
    // Same trail wording as the historical string API.
    if ( i == 0 )
      verdict.reason = "framework '" + chain[i] + "': " + candidate.reason;
    else
      verdict.reason += "; fallback '" + chain[i] + "': " + candidate.reason;
    verdict.candidates.push_back( std::move( candidate ) );
  }
  // Every candidate failed — the historical verdict for this model is the
  // PRIMARY candidate's state (the chain only widens availability, never the
  // failure classification), so the typed refusal is the primary's too.
  verdict.readiness = verdict.candidates.front().readiness;
  verdict.refusal = verdict.candidates.front().refusal;
  return verdict;
}

ModelReadiness evaluateRuntimeReadiness( const ModelInfo &model,
                                         const ModelHardwareCapabilities &hw,
                                         std::string *reason )
{
  const RuntimeReadinessVerdict verdict = evaluateRuntimeReadinessTyped( model, hw );
  if ( reason )
    *reason = verdict.reason;
  return verdict.readiness;
}

ModelRuntimeRegistry &ModelRuntimeRegistry::instance()
{
  static ModelRuntimeRegistry registry;
  return registry;
}

namespace {
/// Platform 8.0 WP-B: the placement policy is a deployment knob, not just a
/// test seam — SICNU_MODEL_PLACEMENT=least_loaded spreads concurrent
/// sessions across cards at construction time (documented in
/// docs/inference/platform-8.md). Unknown tokens keep the 7.0 default.
DevicePlacementPolicy placementPolicyFromEnv()
{
  const QByteArray token = qgetenv( "SICNU_MODEL_PLACEMENT" );
  if ( token.compare( "least_loaded", Qt::CaseInsensitive ) == 0 )
    return DevicePlacementPolicy::LeastLoaded;
  return DevicePlacementPolicy::LowestFitting;
}
} // namespace

ModelRuntimeRegistry::ModelRuntimeRegistry()
    : m_placementPolicy( placementPolicyFromEnv() )
{
  registerProvider( "onnx",
                    []( const ModelInfo &model, const ModelHardwareCapabilities &hw,
                        std::string *errorMessage ) -> ModelRuntimePtr {
                      if ( model.resolvedArtifactPath.empty() )
                      {
                        if ( errorMessage )
                          *errorMessage = "model has no resolved artifact path";
                        return nullptr;
                      }
                      auto session = std::make_shared<OpenCvDnnRuntime>(
                        model.resolvedArtifactPath, model.runtime.gpu, hw );
                      if ( !session->load( errorMessage ) )
                        return nullptr;
                      return session;
                    } );

  // Platform 3.0: the optional ONNX Runtime provider registers itself when
  // compiled in (SICNU_WITH_ONNX_RUNTIME); otherwise this is a no-op stub and
  // models declaring framework "onnxruntime" surface runtime_unavailable.
  registerOnnxRuntimeProvider( *this );
  // Platform 7.0: external provider contracts — same registry seam. The HTTP
  // provider registers when Qt6::Network is compiled in (otherwise a stub);
  // the Python worker provider needs Qt Core alone and registers always.
  // All of them take *this because calling instance() from inside the ctor
  // would re-enter the static initializer.
  registerHttpProvider( *this );
  registerPythonWorkerProvider( *this );
  // Platform 10.0: optional deployment providers — each registers itself when
  // compiled in and degrades to a typed-unavailable stub otherwise, so the
  // DEFAULT build never changes behavior when the dependency is absent.
  registerTensorRTProvider( *this );
  registerOpenVinoProvider( *this );
}

ModelRuntimePtr ModelRuntimeRegistry::acquire( const ModelInfo &model, std::string *errorMessage,
                                               const std::function<bool()> &cancelPredicate )
{
  // Manifest contract → device request. Legacy manifests (no runtime.device)
  // keep the historical Auto behavior: cuda when the model wants GPU and the
  // host offers it, cpu otherwise.
  RequestedDevice request;
  if ( !model.runtime.device.empty() )
  {
    if ( !RequestedDevice::parse( model.runtime.device, &request ) )
    {
      if ( errorMessage )
        *errorMessage = "model '" + model.name + "' declares an unparsable runtime.device '"
                          + model.runtime.device + "' (supported: cpu, cuda, cuda:N, auto)";
      return nullptr;
    }
  }
  return acquire( model, request, errorMessage, cancelPredicate );
}

ModelRuntimePtr ModelRuntimeRegistry::acquire( const ModelInfo &model, const RequestedDevice &request,
                                               std::string *errorMessage,
                                               const std::function<bool()> &cancelPredicate )
{
  const ModelHardwareCapabilities hw = hardware();
  const std::string framework = model.framework;

  // Platform 4.0 session identity: the cache key anchors on the artifact's
  // CONTENT digest (SHA-256 of the bytes) whenever the bytes are readable, so
  // the same path with different bytes can never be served a stale session —
  // the digest differs and the old entry only leaves via LRU eviction. Equal
  // bytes at different paths share one session (weights dominate the memory
  // cost). When the artifact is not locally readable (fake providers in
  // tests, plugin runtimes with virtual references), identity falls back to
  // the path/size/mtime triple — every real provider would fail the load
  // anyway, so no stale-content risk is introduced.
  const std::string digest = contentDigestFor( model );
  // Platform 12.0: the ledger holder carries the framework — the provider
  // fallback chain can legitimately hold the same bytes under two
  // frameworks, and the ledger must not under-account them as one holder.
  // (identityComponent is completed UNDER the lock below, where the
  // provider traits are copied — R30-T02 R1-3: reading m_providers before
  // the mutex raced a concurrent registerProvider.)
  std::unique_lock<std::mutex> lock( m_mutex );
  // Idle eviction runs once per acquire attempt, BEFORE the cache lookup —
  // a stale entry must be dropped, not served (contract: "dropped on the
  // next acquire"). Cheap when the idle window is disabled.
  evictExpiredLocked( QDateTime::currentMSecsSinceEpoch() );
  // Copy the provider entry out: the factory runs OUTSIDE the lock, where a
  // concurrent registerProvider could otherwise invalidate the iterator.
  ModelRuntimeFactory factory;
  ProviderTraits traits;
  std::string loadContract;
  {
    const auto provider = m_providers.find( framework );
    if ( provider != m_providers.end() && provider->second.traits.loadContractIdentity )
    {
      // R30-T02 (WP03): the loading CONTRACT joins the identity when the
      // provider pins configuration into the session (HTTP endpoint /
      // timeout / body limit, python worker script, ...). Without it two
      // models with identical bytes but different endpoints shared one
      // cached session and the second request silently talked to the FIRST
      // endpoint. Read under the lock together with the traits copy.
      loadContract = provider->second.traits.loadContractIdentity( model );
    }
    if ( provider == m_providers.end() )
    {
      lock.unlock();
      if ( errorMessage )
      {
        // R15-C C16 (B2): the generic sentence plus the provider's own
        // recovery text (empty for built-in frameworks and when the optional
        // provider IS compiled in).
        *errorMessage = "no runtime provider available for framework '" + framework + "' in this build";
        const std::string hint = unavailableReason( framework );
        if ( !hint.empty() )
          *errorMessage += " — " + hint;
      }
      return nullptr;
    }
    factory = provider->second.factory;
    traits = provider->second.traits;
  }
  // R30-T02 (WP03, R1-3): completed under the lock from the traits copy —
  // identity = framework | digest | loading contract.
  const std::string identityComponent = ( framework.empty() ? std::string( "-" ) : framework )
                                          + "|"
                                          + ( digest.empty() ? identityFallbackFor( model ) : digest )
                                          + ( loadContract.empty() ? std::string()
                                                                   : "|load:" + loadContract );

  // Platform 9.0: DIRECT-CUDA runtimes (traits.maxAddressableCudaIndex > 0 —
  // the onnxruntime provider) resolve against the REAL driver probe
  // (cudaRuntimeAvailable); the opencv_dnn backend keeps the historical
  // cv::dnn-backend gate. One effective view feeds resolution, the pressure
  // valve AND the factory so readiness, acquire and the session agree.
  ModelHardwareCapabilities effectiveHw = hw;
  if ( traits.maxAddressableCudaIndex > 0 && hw.cudaRuntimeAvailable )
    effectiveHw.cudaAvailable = true;

  // Platform 4.0 device resolution (deterministic pure function), Platform
  // 7.0 ledger-aware: the planner's per-device free VRAM feeds the choice so
  // auto picks the lowest FITTING index and explicit cuda:N must fit its card.
  ResolvedDevice device;
  std::string deviceWhy;
  const int maxIndex = std::min( hw.cudaDeviceCount - 1, traits.maxAddressableCudaIndex );
  const auto buildFreeList = [ & ]() {
    const DeviceInventory inventory = DeviceInventory::fromHardware( effectiveHw );
    std::vector<int> freeMbByIndex;
    if ( maxIndex >= 0 )
    {
      freeMbByIndex.resize( static_cast<std::size_t>( maxIndex ) + 1, -1 );
      for ( int i = 0; i <= maxIndex; ++i )
      {
        const DeviceInfo *info = inventory.device( i );
        // Seed the ledger capacity from the inventory (idempotent): without
        // this the production path never registers a capacity and freeMb
        // would read 0, silently demoting every GPU request to cpu.
        if ( info && info->vramCapacityMb > 0 )
          m_ledger->setCapacity( i, info->vramCapacityMb );
        // Platform 9.0: the free verdict is the HONEST minimum of what the
        // ledger still reserves for sessions and what the driver reports as
        // physically free (other processes on the card count). Either source
        // alone is used as-is; both unknown stays -1 (unenforced, -1 ignored).
        const int ledgerFree =
          info && info->vramCapacityMb > 0 ? m_ledger->freeMb( i ) : -1;
        const int realFree = info ? info->freeVramMb : -1;
        int freeMb = -1;
        if ( ledgerFree >= 0 && realFree >= 0 )
          freeMb = std::min( ledgerFree, realFree );
        else if ( ledgerFree >= 0 )
          freeMb = ledgerFree;
        else
          freeMb = realFree;
        // swarm-review OPS-RT-2: this identity's OWN cached reservations on
        // this device do not compete with this acquisition — a live session
        // for the same (framework, identity) is exactly what the cache
        // lookup below serves, and its booking already stands. Counting it
        // as competing VRAM starved the SECOND acquire of a loaded model:
        // `auto` silently demoted to a second CPU session (cache-key
        // mismatch → duplicate load of live weights) and an explicit
        // cuda:N was refused outright. The ledger remains the admission
        // authority — this only corrects the FIT verdict, and a peer's or
        // another model's reservation is never discounted.
        int ownReservedMb = 0;
        for ( const auto &cached : m_cache )
        {
          if ( cached.second.identity != identityComponent || cached.second.cudaIndex != i )
            continue;
          if ( cached.second.session && cached.second.reservedVramMb > 0 )
            ownReservedMb += cached.second.reservedVramMb;
        }
        if ( freeMb >= 0 && ownReservedMb > 0 )
          freeMb += ownReservedMb;
        freeMbByIndex[static_cast<std::size_t>( i )] = freeMb;
      }
    }
    return freeMbByIndex;
  };
  if ( !resolveDevice( request, effectiveHw, model.runtime.gpu, model.runtime.estimatedVramMb,
                       traits.maxAddressableCudaIndex, model.runtime.cpuFallback,
                       buildFreeList(), m_placementPolicy, &device, &deviceWhy ) )
  {
    // R9 coalescing (PR #1469 review): BEFORE any eviction pass — a peer's
    // in-flight load of the same identity may already hold the only ticket
    // this request needs, and this refusal is an illusion created by that
    // very load. Riding it evicts nothing and books no second ticket. When
    // no compatible flight exists (or the peer's load failed and unwound
    // its reservation), nullptr comes back with the lock held and the
    // pressure valve below proceeds as before.
    if ( ModelRuntimePtr ridden = rideInFlightOnRefusal( identityComponent, request, lock, cancelPredicate ) )
      return ridden;
    if ( cancelPredicate && cancelPredicate() )
    {
      lock.unlock();
      if ( errorMessage )
        *errorMessage = "Model acquisition cancelled";
      return nullptr;
    }
    // Platform 7.0 pressure valve on the RESOLUTION path: a GPU-fit refusal
    // may be recoverable by evicting cached sessions — ONE bounded pass over
    // the addressable devices, then a single resolution retry. A request the
    // hardware cannot honor (bad index, no CUDA, cpu request) stays refused:
    // eviction cannot create hardware. Models allowing CPU fallback never
    // reach this refusal through auto (they demote), so eviction only serves
    // runs that demand GPU.
    bool recovered = false;
    if ( model.runtime.gpu && effectiveHw.cudaAvailable && maxIndex >= 0
         && request.kind != RequestedDevice::Kind::Cpu )
    {
      // Explicit cuda:N evicts ONLY that device; auto sweeps every
      // addressable device. Either way: one bounded pass, one retry.
      if ( request.kind == RequestedDevice::Kind::Cuda )
        evictDeviceLocked( request.cudaIndex );
      else
      {
        for ( int i = 0; i <= maxIndex; ++i )
          evictDeviceLocked( i );
      }
      recovered = resolveDevice( request, effectiveHw, model.runtime.gpu, model.runtime.estimatedVramMb,
                                 traits.maxAddressableCudaIndex, model.runtime.cpuFallback,
                                 buildFreeList(), m_placementPolicy, &device, &deviceWhy );
    }
    if ( !recovered )
    {
      // A GPU-demanding request that failed even after the eviction pass is
      // a device-capacity refusal — tagged so payloads and the failure
      // taxonomy classify it as DeviceUnavailable.
      if ( model.runtime.gpu && request.kind != RequestedDevice::Kind::Cpu
           && deviceWhy.find( "cpu_fallback" ) != std::string::npos )
        deviceWhy = "device unavailable — " + deviceWhy;
      lock.unlock();
      if ( errorMessage )
        *errorMessage = "cannot honor device request '" + request.toString() + "' for model '"
                          + model.name + "': " + ( deviceWhy.empty() ? std::string( "unresolvable" )
                                                                     : deviceWhy );
      return nullptr;
    }
  }
  const std::string key = framework + "|" + device.toString() + "|" + identityComponent;

  // #1455: the ledger holder names the SESSION INSTANCE this acquisition may
  // load, never the bare model identity. A recycled corpse can stay held past
  // the cache by an ensemble member (model_ensemble.cpp MemberRun.session),
  // keeping its wrapper deleter pending arbitrarily long; under a shared
  // identity key that late release erased the REPLACEMENT session's
  // reservation — the ledger read 0 for a physically-occupied device and
  // admitted past capacity. The per-acquisition ticket keeps every
  // reserve/release pair disjoint; the identity prefix stays for
  // observability.
  static std::atomic<std::uint64_t> holderTicket{ 0 };
  const std::string ledgerHolder =
    identityComponent + "#" + std::to_string( holderTicket.fetch_add( 1 ) + 1 );

  const int estimateMb = model.runtime.estimatedVramMb;
  // Platform 7.0 admission: the acquisition reserves its manifest estimate on
  // the resolved GPU device for the session it is about to load (bounded,
  // deterministic, never a scheduler). Reservations on CPU are a no-op.
  // #1455: admission runs AFTER the cache lookup — a live cache hit serves a
  // session whose booking already stands and must neither re-book nor be
  // refused against it. On failure the lock is RELEASED and the typed reason
  // lands in *errorMessage (and admitReason, for the in-flight broadcast —
  // #R9); the caller must return immediately.
  std::string admitReason;
  const auto admit = [ & ]() {
    if ( !( device.gpu && estimateMb > 0 ) )
      return true;
    std::string admitWhy;
    if ( m_ledger->tryReserve( device.cudaIndex, estimateMb, ledgerHolder, &admitWhy ) )
      return true;
    // Memory-pressure valve: ONE bounded eviction pass over the sessions
    // pinned to this device, then a single retry. No loops, no queueing.
    evictDeviceLocked( device.cudaIndex );
    if ( m_ledger->tryReserve( device.cudaIndex, estimateMb, ledgerHolder, &admitWhy ) )
      return true;
    admitReason = "cannot honor device request '" + request.toString() + "' for model '"
                  + model.name + "': device unavailable — " + admitWhy;
    lock.unlock();
    if ( errorMessage )
      *errorMessage = admitReason;
    return false;
  };

  const auto cached = m_cache.find( key );
  if ( cached != m_cache.end() && cached->second.session
       && !cached->second.session->permanentlyUnavailable() )
  {
    // Live cache hit: serve as before.
    cached->second.lastUsed = ++m_useCounter;
    cached->second.lastUsedMs = QDateTime::currentMSecsSinceEpoch();
    ++m_cacheHits;
    return cached->second.session;
  }

  // This thread intends to LOAD a new session for `key` (plain miss, or a
  // corpse recycle). R9 in-flight coalescing (PR #1469 review): register as
  // the loader, or wait for the peer already loading this key — a same-key
  // peer must never take its own VRAM admission (false refusal while the
  // identical session loads) nor pay a second factory call.
  std::shared_ptr<InFlightLoad> flight;
  for ( ;; )
  {
    const auto existing = m_inFlight.find( key );
    if ( existing == m_inFlight.end() )
    {
      flight = std::make_shared<InFlightLoad>();
      flight->identity = identityComponent;
      flight->key = key;
      flight->device = device;
      m_inFlight.emplace( key, flight );
      break; // this thread is the loader
    }
    flight = existing->second;
    ++m_coalescedWaits;
    while ( !flight->done )
    {
      if ( cancelPredicate && cancelPredicate() )
      {
        --m_coalescedWaits;
        lock.unlock();
        if ( errorMessage )
          *errorMessage = "Model acquisition cancelled";
        return nullptr;
      }
      flight->cv.wait_for( lock, std::chrono::milliseconds( 100 ), [ &flight ] { return flight->done; } );
    }
    if ( cancelPredicate && cancelPredicate() )
    {
      --m_coalescedWaits;
      lock.unlock();
      if ( errorMessage )
        *errorMessage = "Model acquisition cancelled";
      return nullptr;
    }
    if ( !flight->session )
    {
      // Failure broadcast: the waiter receives the loader's own typed
      // reason and does not silently re-attempt (a retry would re-pay the
      // load the peer already failed).
      lock.unlock();
      if ( errorMessage )
        *errorMessage = flight->error;
      return nullptr;
    }
    const auto served = m_cache.find( key );
    if ( served != m_cache.end() && served->second.session )
    {
      served->second.lastUsed = ++m_useCounter;
      served->second.lastUsedMs = QDateTime::currentMSecsSinceEpoch();
      ++m_cacheHits;
      ModelRuntimePtr session = served->second.session;
      lock.unlock();
      return session;
    }
    // The winner's entry was evicted before we woke (LRU churn under us):
    // loop — become the loader (or wait on the next flight).
  }
  ++m_cacheMisses;

  // Exception safety for the flight (R9 review): the loader registers above
  // and publishes below; an unexpected throw in between (allocation in the
  // cache insert, the LRU sweep, ledger bookkeeping — reachable under OOM)
  // would leave done == false forever, parking every later same-key acquire
  // on a cv that nobody notifies. The guard publishes a typed failure unless
  // a normal path already did (finishInFlight is idempotent via `published`).
  struct FlightGuard
  {
    ModelRuntimeRegistry *registry;
    std::string key;
    std::shared_ptr<InFlightLoad> flight;
    std::unique_lock<std::mutex> *lock;
    ~FlightGuard()
    {
      // finishInFlight takes m_mutex. The loader's unique_lock (declared
      // before this guard, so destroyed AFTER it) may still own the mutex
      // when an exception unwinds through this destructor — locking again
      // there self-deadlocks and every same-key waiter hangs forever (#1944).
      if ( lock != nullptr && lock->owns_lock() )
        lock->unlock();
      registry->finishInFlight( key, flight, nullptr, "model session load aborted" );
    }
  } flightGuard{ this, key, flight, &lock };

  // Re-resolve the corpse AFTER the wait loop: `cached` was taken before the
  // cv.wait, which releases m_mutex — a concurrent LRU eviction or release()
  // may have erased (or rehashed) that node, leaving the iterator dangling
  // (R9 review P1: the corpse-recycle path then read a freed node's
  // shared_ptr control block).
  const auto corpseEntry = m_cache.find( key );
  if ( corpseEntry != m_cache.end() && corpseEntry->second.session
       && corpseEntry->second.session->permanentlyUnavailable() )
  {
    // Track 13 crash recovery: a session that reports itself permanently
    // unavailable (its external worker died with the restart budget
    // exhausted) is a corpse — every forward it would run throws, forever.
    // Recycle instead of serving: unbook the corpse's dead VRAM, destroy the
    // corpse OUTSIDE the lock, then admit + load the replacement through the
    // normal path. The corpse's #1160 deleter may stay pending arbitrarily
    // long while an ensemble member holds the session; it releases a ticket
    // disjoint from the replacement's (#1455), so no release ordering can
    // ever erase the replacement's reservation.
    ModelRuntimePtr corpse = corpseEntry->second.session;
    // #1455: permanentlyUnavailable means the external worker is gone for
    // good — its VRAM is already physically free. Release the corpse's own
    // ticket NOW so admission below judges the honest free amount; the
    // corpse wrapper's release, whenever the last holder drops it, is an
    // idempotent no-op against this disjoint ticket.
    if ( corpseEntry->second.cudaIndex >= 0 && corpseEntry->second.reservedVramMb > 0 )
      m_ledger->release( corpseEntry->second.cudaIndex, corpseEntry->second.reservedVramMb,
                         corpseEntry->second.ledgerHolder );
    m_cache.erase( key );
    ++m_evictions;
    lock.unlock();
    corpse.reset(); // destroy the model FIRST — never admit onto live VRAM
    lock.lock();
  }
  if ( !admit() )
  {
    finishInFlight( key, flight, nullptr, admitReason );
    return nullptr;
  }
  lock.unlock();

  // Load outside the registry lock: weight parsing is slow and must not
  // block concurrent acquires of other models. The factory sees the RESOLVED
  // gpu decision via a copy of the manifest contract (providers keep reading
  // runtime.gpu — the single source both paths share). The resolved CUDA
  // index travels with it so multi-device providers bind to exactly the
  // device the cache key was built from.
  ModelInfo effective = model;
  effective.runtime.gpu = device.gpu;
  effective.runtime.resolvedCudaIndex = device.gpu ? device.cudaIndex : 0;
  std::string error;
  ModelRuntimePtr session;
  try
  {
    session = factory( effective, effectiveHw, &error );
  }
  catch ( ... )
  {
    // The failed acquisition must return its reservation even when the
    // factory throws — otherwise this session's ticket stays reserved forever
    // and every later acquire of this model is refused.
    if ( device.gpu && estimateMb > 0 )
    {
      lock.lock();
      m_ledger->release( device.cudaIndex, estimateMb, ledgerHolder );
      lock.unlock();
    }
    finishInFlight( key, flight, nullptr, "model session load threw" );
    throw;
  }
  if ( !session )
  {
    // The failed acquisition must return its reservation — admission and
    // load are one transaction.
    if ( device.gpu && estimateMb > 0 )
    {
      lock.lock();
      m_ledger->release( device.cudaIndex, estimateMb, ledgerHolder );
      lock.unlock();
    }
    const std::string failure = error.empty() ? "failed to load model session" : error;
    finishInFlight( key, flight, nullptr, failure );
    if ( errorMessage )
      *errorMessage = failure;
    return nullptr;
  }

  lock.lock();
  // Re-run idle eviction: time passed while the weights were loading.
  // Another thread may have loaded the same key meanwhile; prefer theirs and
  // let ours be released, keeping the cache size invariant simple. Known
  // bound: if the raced entry died while we were loading, it is served once
  // more (one failed forward) and recycled by the NEXT acquire — reaping it
  // here would destroy a model under the registry lock; its #1160 deleter
  // (#1455: a per-instance ticket) can never erase our reservation anyway.
  // (R9 note: same-key loads now coalesce through m_inFlight, so this is
  // defense in depth for exotic paths — e.g. a releaseAll()-cleared flight
  // racing a legacy loader.)
  const auto raced = m_cache.find( key );
  if ( raced != m_cache.end() )
  {
    raced->second.lastUsed = ++m_useCounter;
    raced->second.lastUsedMs = QDateTime::currentMSecsSinceEpoch();
    // #1455: the raced entry keeps its OWN ticket's booking; this
    // acquisition's admission must unwind — the winner's session (whose
    // wrapper owns the only surviving reservation for this key) is what the
    // caller leaves with, so nothing of ours may stay booked.
    if ( device.gpu && estimateMb > 0 )
      m_ledger->release( device.cudaIndex, estimateMb, ledgerHolder );
    ModelRuntimePtr racedSession = raced->second.session;
    lock.unlock();
    finishInFlight( key, flight, racedSession, std::string() );
    return racedSession;
  }
  CacheEntry entry;
  entry.lastUsed = ++m_useCounter;
  entry.lastUsedMs = QDateTime::currentMSecsSinceEpoch();
  // swarm-review OPS-RT-2: record the identity component so a later
  // acquisition of the SAME identity can discount its own cached
  // reservations from the fit verdict (see buildFreeList).
  entry.identity = identityComponent;
  entry.cudaIndex = device.gpu ? device.cudaIndex : -1;
  entry.reservedVramMb = device.gpu ? std::max( 0, estimateMb ) : 0;
  entry.ledgerHolder = ledgerHolder;
  // #1160: the reservation is tied to the SESSION's lifetime, not the
  // cache entry's. An ensemble holds MemberRun.session beyond eviction;
  // releasing the reservation on LRU drop while members still executed
  // under-counted physically-occupied VRAM and let concurrent admission
  // over-commit the device (ADR 0171 D3: the ledger is the admission
  // authority). The wrapper's deleter releases the ledger AFTER the
  // model is destroyed (never admitting onto still-occupied memory), and
  // the shared ledger pointer keeps the release safe even if the registry
  // object itself is gone by then. #1455: the holder is the per-instance
  // ticket minted above, so this release can only ever unwind THIS
  // session's booking — never a replacement admitted under the same model
  // identity.
  if ( entry.cudaIndex >= 0 && entry.reservedVramMb > 0 && !entry.ledgerHolder.empty() )
  {
    const auto ledger = m_ledger;
    const int cudaIndex = entry.cudaIndex;
    const int reservedMb = entry.reservedVramMb;
    const std::string holder = entry.ledgerHolder;
    ModelRuntimePtr base = session;
    session = ModelRuntimePtr( base.get(), [ base, ledger, cudaIndex, reservedMb, holder ]( IModelRuntime * ) mutable {
        base.reset(); // destroy the model FIRST — never admit onto live VRAM
        ledger->release( cudaIndex, reservedMb, holder );
    } );
  }
  entry.session = session;
  m_cache[key] = std::move( entry );
  ++m_totalLoaded;
  while ( m_cache.size() > m_maxSessions )
  {
    auto lru = m_cache.begin();
    for ( auto it = m_cache.begin(); it != m_cache.end(); ++it )
    {
      if ( it->second.lastUsed < lru->second.lastUsed )
        lru = it;
    }
    dropReservationLocked( lru->second );
    m_cache.erase( lru );
    ++m_evictions;
  }
  lock.unlock();
  // Broadcast the session to any same-key waiters (they ride THIS ticket —
  // no second admission, no second load).
  finishInFlight( key, flight, session, std::string() );
  return session;
}

void ModelRuntimeRegistry::finishInFlight( const std::string &key,
                                           const std::shared_ptr<InFlightLoad> &flight,
                                           ModelRuntimePtr session, const std::string &error )
{
  {
    std::lock_guard<std::mutex> lock( m_mutex );
    // Idempotent: the exception-safety scope guard may run after a normal
    // path already published (double publish would resurrect a failed
    // verdict over a good session).
    if ( flight->published )
      return;
    // Only the flight that still owns the map slot may unregister it — a
    // defensive identity check (the loader always owns it today).
    const auto it = m_inFlight.find( key );
    if ( it != m_inFlight.end() && it->second == flight )
      m_inFlight.erase( it );
    flight->session = std::move( session );
    flight->error = error;
    flight->done = true;
    flight->published = true;
  }
  flight->cv.notify_all();
}

ModelRuntimePtr ModelRuntimeRegistry::rideInFlightOnRefusal( const std::string &identity,
                                                            const RequestedDevice &request,
                                                            std::unique_lock<std::mutex> &lock,
                                                            const std::function<bool()> &cancelPredicate )
{
  // Caller holds m_mutex on a FAILED device resolution. Compatibility: same
  // identity, GPU target (this refusal path exists only for GPU-demanding
  // requests — CPU resolution never fails), and an explicit cuda:N only
  // rides the flight loading exactly that index. Auto rides any GPU flight:
  // that is the choice auto would have made with the ticket's free budget.
  std::shared_ptr<InFlightLoad> flight;
  for ( const auto &entry : m_inFlight )
  {
    const auto &candidate = entry.second;
    if ( candidate->identity != identity || !candidate->device.gpu )
      continue;
    if ( request.kind == RequestedDevice::Kind::Cuda
         && candidate->device.cudaIndex != request.cudaIndex )
      continue;
    flight = candidate;
    break;
  }
  if ( !flight )
    return nullptr; // lock stays held: caller proceeds to the valve/refusal
  ++m_coalescedWaits;
  while ( !flight->done )
  {
    if ( cancelPredicate && cancelPredicate() )
    {
      --m_coalescedWaits;
      return nullptr;
    }
    flight->cv.wait_for( lock, std::chrono::milliseconds( 100 ), [ &flight ] { return flight->done; } );
  }
  if ( cancelPredicate && cancelPredicate() )
  {
    --m_coalescedWaits;
    return nullptr;
  }
  if ( !flight->session )
    return nullptr; // peer's load failed and unwound its ticket: honest refusal
  const auto served = m_cache.find( flight->key );
  if ( served == m_cache.end() || !served->second.session )
    return nullptr; // evicted mid-ride: the caller's refusal stands
  // Same corpse gate the cache-hit path applies (#1455/Track 13): a session
  // that reported itself permanently unavailable must never be handed out,
  // even to a rider — every forward on it would throw forever. Refusing here
  // (lock held) sends the caller down its own typed-refusal path.
  if ( served->second.session->permanentlyUnavailable() )
    return nullptr;
  served->second.lastUsed = ++m_useCounter;
  served->second.lastUsedMs = QDateTime::currentMSecsSinceEpoch();
  ++m_cacheHits;
  ModelRuntimePtr session = served->second.session;
  lock.unlock();
  return session; // ridden: one ticket, one load, two callers served
}

Json::Value ProviderSelectionReport::toJson() const
{
  Json::Value out( Json::objectValue );
  if ( !resolvedFramework.empty() )
    out["resolved_framework"] = resolvedFramework;
  Json::Value attemptsJson( Json::arrayValue );
  for ( const Attempt &attempt : attempts )
  {
    Json::Value a( Json::objectValue );
    a["framework"] = attempt.framework;
    a["provider_registered"] = attempt.providerRegistered;
    a["device_resolved"] = attempt.deviceResolved;
    a["loaded"] = attempt.loaded;
    if ( !attempt.detail.empty() )
      a["detail"] = attempt.detail;
    attemptsJson.append( a );
  }
  out["attempts"] = attemptsJson;
  return out;
}

ModelRuntimePtr ModelRuntimeRegistry::acquireWithFallback( const ModelInfo &model,
                                                           const RequestedDevice *explicitDevice,
                                                           std::string *errorMessage,
                                                           ProviderSelectionReport *report,
                                                           const std::function<bool()> &cancelPredicate )
{
  ProviderSelectionReport localReport;
  ProviderSelectionReport &out = report ? *report : localReport;

  // Candidate order: primary first, then the declared fallback chain. The
  // catalog parse already rejects duplicates and self-references; a
  // programmatically built ModelInfo gets the same dedup guard here.
  std::vector<std::string> chain;
  chain.push_back( model.framework );
  for ( const std::string &fallback : model.runtime.frameworkFallback )
  {
    if ( !fallback.empty() && fallback != model.framework
         && std::find( chain.begin(), chain.end(), fallback ) == chain.end() )
      chain.push_back( fallback );
  }

  std::string allAttempts;
  for ( const std::string &framework : chain )
  {
    if ( cancelPredicate && cancelPredicate() )
    {
      if ( errorMessage )
        *errorMessage = "Model acquisition cancelled";
      return nullptr;
    }
    ProviderSelectionReport::Attempt attempt;
    attempt.framework = framework;
    attempt.providerRegistered = hasProvider( framework );

    if ( !attempt.providerRegistered )
    {
      attempt.detail = "no runtime provider available for framework '" + framework + "' in this build";
    }
    else
    {
      // Device resolution runs INSIDE acquire(): marking the attempt
      // device-resolved before the call claimed a fact the code had not yet
      // established (and never established at all when the load failed),
      // so the selection report read as factually successful resolution
      // even for a candidate that died in device admission. The flag is now
      // only set once the session exists — the one state that proves the
      // device was resolved.
      ModelInfo candidate = model;
      candidate.framework = framework;
      std::string attemptError;
      ModelRuntimePtr session;
      if ( explicitDevice )
        session = acquire( candidate, *explicitDevice, &attemptError, cancelPredicate );
      else
        session = acquire( candidate, &attemptError, cancelPredicate );
      if ( session )
      {
        attempt.deviceResolved = true;
        attempt.loaded = true;
        out.attempts.push_back( std::move( attempt ) );
        out.resolvedFramework = framework;
        if ( errorMessage )
          errorMessage->clear();
        return session;
      }
      if ( cancelPredicate && cancelPredicate() )
      {
        if ( errorMessage )
          *errorMessage = attemptError.empty() ? "Model acquisition cancelled" : attemptError;
        return nullptr;
      }
      attempt.detail = attemptError.empty() ? "failed to load model session" : attemptError;
    }

    // Every candidate — won, lost or skipped — lands in the report. Read the
    // detail BEFORE the move (moved-from strings are unspecified).
    const std::string attemptDetail = attempt.detail;
    out.attempts.push_back( std::move( attempt ) );
    if ( !allAttempts.empty() )
      allAttempts += "; ";
    allAttempts += "framework '" + framework + "': " + attemptDetail;
  }

  if ( errorMessage )
    *errorMessage = "no provider in the chain could load model '" + model.name
                      + "' (same artifact, tried in declared order): " + allAttempts;
  return nullptr;
}

void ModelRuntimeRegistry::evictExpiredLocked( std::int64_t nowMs )
{
  if ( m_idleEvictionMs == 0 )
    return; // disabled
  for ( auto it = m_cache.begin(); it != m_cache.end(); )
  {
    if ( nowMs - it->second.lastUsedMs > static_cast<std::int64_t>( m_idleEvictionMs ) )
    {
      dropReservationLocked( it->second );
      it = m_cache.erase( it );
      ++m_evictions;
    }
    else
      ++it;
  }
}

void ModelRuntimeRegistry::dropReservationLocked( const CacheEntry &entry )
{
  // #1160: reservations follow the SESSION, released by the wrapper
  // deleter installed at acquisition when the last reference drops.
  // Erasing the cache entry only drops the registry's own reference —
  // an externally held session (ensemble member) keeps its reservation,
  // which is exactly the occupancy the ledger must keep counting.
  (void)entry;
}

void ModelRuntimeRegistry::evictDeviceLocked( int cudaIndex )
{
  // LRU-ordered eviction of the sessions pinned to one device. Called only
  // from the failed-admission path: ONE pass, bounded by the cache size.
  std::vector<std::unordered_map<std::string, CacheEntry>::iterator> victims;
  for ( auto it = m_cache.begin(); it != m_cache.end(); ++it )
    if ( it->second.cudaIndex == cudaIndex )
      victims.push_back( it );
  std::sort( victims.begin(), victims.end(),
             []( const auto &a, const auto &b ) { return a->second.lastUsed < b->second.lastUsed; } );
  for ( auto &victim : victims )
  {
    dropReservationLocked( victim->second );
    m_cache.erase( victim );
    ++m_evictions;
  }
}

void ModelRuntimeRegistry::releaseAll()
{
  std::lock_guard<std::mutex> lock( m_mutex );
  for ( auto &entry : m_cache )
    dropReservationLocked( entry.second );
  m_cache.clear();
}

void ModelRuntimeRegistry::release( const std::string &framework, const std::string &identity )
{
  if ( identity.empty() )
    return; // an empty identity would suffix-match everything — refuse by contract
  std::lock_guard<std::mutex> lock( m_mutex );
  const std::string prefix = framework + "|";
  const std::string component = "|" + framework + "|" + identity;
  for ( auto it = m_cache.begin(); it != m_cache.end(); )
  {
    const std::string &key = it->first;
    const std::string::size_type position = key.find( component, prefix.size() );
    bool matches = false;
    if ( position != std::string::npos && key.compare( 0, prefix.size(), prefix ) == 0 )
    {
      const std::string remainder = key.substr( position + component.size() );
      // Raw artifact identity selects every device/load configuration. A
      // caller that includes |load: selects only that exact configuration.
      matches = remainder.empty() || remainder.starts_with( "|load:" );
    }
    if ( matches )
    {
      dropReservationLocked( it->second );
      it = m_cache.erase( it );
    }
    else
      ++it;
  }
}

void ModelRuntimeRegistry::setMaxCachedSessions( std::size_t maxSessions )
{
  std::lock_guard<std::mutex> lock( m_mutex );
  m_maxSessions = std::max<std::size_t>( 1, maxSessions );
  while ( m_cache.size() > m_maxSessions )
  {
    auto lru = m_cache.begin();
    for ( auto it = m_cache.begin(); it != m_cache.end(); ++it )
    {
      if ( it->second.lastUsed < lru->second.lastUsed )
        lru = it;
    }
    dropReservationLocked( lru->second );
    m_cache.erase( lru );
  }
}

std::size_t ModelRuntimeRegistry::maxCachedSessions() const
{
  std::lock_guard<std::mutex> lock( m_mutex );
  return m_maxSessions;
}

std::size_t ModelRuntimeRegistry::cachedSessionCount() const
{
  std::lock_guard<std::mutex> lock( m_mutex );
  return m_cache.size();
}

std::size_t ModelRuntimeRegistry::totalSessionsLoaded() const
{
  std::lock_guard<std::mutex> lock( m_mutex );
  return m_totalLoaded;
}

void ModelRuntimeRegistry::resetLoadCount()
{
  std::lock_guard<std::mutex> lock( m_mutex );
  m_totalLoaded = 0;
}

void ModelRuntimeRegistry::setIdleEvictionMs( std::uint64_t idleMs )
{
  std::lock_guard<std::mutex> lock( m_mutex );
  m_idleEvictionMs = idleMs;
}

std::uint64_t ModelRuntimeRegistry::idleEvictionMs() const
{
  std::lock_guard<std::mutex> lock( m_mutex );
  return m_idleEvictionMs;
}

ModelRuntimeRegistry::PoolStats ModelRuntimeRegistry::poolStats() const
{
  std::lock_guard<std::mutex> lock( m_mutex );
  PoolStats stats;
  stats.cachedSessions = m_cache.size();
  stats.maxSessions = m_maxSessions;
  stats.totalLoads = m_totalLoaded;
  stats.cacheHits = m_cacheHits;
  stats.cacheMisses = m_cacheMisses;
  stats.evictions = m_evictions;
  stats.coalescedWaits = m_coalescedWaits;
  return stats;
}

void ModelRuntimeRegistry::registerProvider( const std::string &framework, ModelRuntimeFactory factory,
                                             const ProviderTraits &traits )
{
  std::lock_guard<std::mutex> lock( m_mutex );
  m_providers[framework] = ProviderEntry{ std::move( factory ), traits };
}

bool ModelRuntimeRegistry::hasProvider( const std::string &framework ) const
{
  std::lock_guard<std::mutex> lock( m_mutex );
  return m_providers.find( framework ) != m_providers.end();
}

std::optional<ProviderTraits> ModelRuntimeRegistry::providerTraits( const std::string &framework ) const
{
  std::lock_guard<std::mutex> lock( m_mutex );
  const auto it = m_providers.find( framework );
  if ( it == m_providers.end() )
    return std::nullopt;
  return it->second.traits;
}

std::string ModelRuntimeRegistry::unavailableReason( const std::string &framework ) const
{
  // R15-C C16 (B2): the optional providers each spell their own recovery
  // path; without this dispatch that text was dead code and every
  // degraded-build user got the same opaque sentence. The functions return
  // an empty string when the provider IS compiled in (nothing to recover
  // from) and when the framework has no optional provider at all.
  if ( framework == "onnxruntime" )
    return onnxRuntimeUnavailableReason();
  if ( framework == "tensorrt" )
    return tensorRTUnavailableReason();
  if ( framework == "openvino" )
    return openVinoUnavailableReason();
  if ( framework == "http" )
    return httpProviderUnavailableReason();
  return {};
}

ModelHardwareCapabilities ModelRuntimeRegistry::hardware() const
{
  {
    std::lock_guard<std::mutex> lock( m_mutex );
    if ( m_hardwareOverride )
      return *m_hardwareOverride;
  }
  // detect() runs OUTSIDE the registry mutex: it enters OpenCV CUDA / NVML
  // probing — library code the registry does not control — and any probe
  // path that re-entered the registry (a provider hook, a future override
  // query) would deadlock the non-recursive mutex. Detection is a pure
  // function of the machine, so nothing here needs the lock.
  return ModelHardwareCapabilities::detect();
}

void ModelRuntimeRegistry::setHardwareForTest( const std::optional<ModelHardwareCapabilities> &capabilities )
{
  std::lock_guard<std::mutex> lock( m_mutex );
  m_hardwareOverride = capabilities;
}

// --- Platform 8.0 WP-B: policy + pressure observability ----------------------

void ModelRuntimeRegistry::setPlacementPolicy( DevicePlacementPolicy policy )
{
  std::lock_guard<std::mutex> lock( m_mutex );
  m_placementPolicy = policy;
}

DevicePlacementPolicy ModelRuntimeRegistry::placementPolicy() const
{
  std::lock_guard<std::mutex> lock( m_mutex );
  return m_placementPolicy;
}

std::vector<VramLedger::DeviceState> ModelRuntimeRegistry::deviceReport() const
{
  std::lock_guard<std::mutex> lock( m_mutex );
  return m_ledger->snapshot();
}

} // namespace sicnu::operators::runtime
