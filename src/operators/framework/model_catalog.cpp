// src/operators/framework/model_catalog.cpp
#include "model_catalog.h"

#include "artifact_digest.h"
#include "bounded_math.h"

#include "geospatial/remote/offline_gate.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>

#include <algorithm>
#include <cstdlib>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>

namespace sicnu::operators {

namespace {

std::mutex &catalogMutex()
{
  static std::mutex mutex;
  return mutex;
}

QString normalizedChecksum( const std::string &declared )
{
  QString s = QString::fromStdString( declared ).trimmed();
  if ( s.startsWith( QStringLiteral( "sha256:" ), Qt::CaseInsensitive ) )
    s.remove( 0, 7 );
  s.remove( ' ' );
  return s.toLower();
}

std::vector<std::string> parseStringArray( const QJsonObject &obj, const QString &key )
{
  std::vector<std::string> out;
  const QJsonValue v = obj.value( key );
  if ( v.isArray() )
  {
    for ( const auto &e : v.toArray() )
      out.push_back( e.toString().toStdString() );
  }
  else if ( v.isString() )
  {
    out.push_back( v.toString().toStdString() );
  }
  return out;
}

std::vector<double> parseDoubleArray( const QJsonObject &obj, const QString &key )
{
  std::vector<double> out;
  const QJsonValue v = obj.value( key );
  if ( v.isArray() )
  {
    for ( const auto &e : v.toArray() )
    {
      if ( e.isDouble() )
        out.push_back( e.toDouble() );
    }
  }
  else if ( v.isDouble() )
  {
    out.push_back( v.toDouble() );
  }
  return out;
}

void appendJsonArray( Json::Value &out, const char *key, const std::vector<std::string> &values )
{
  Json::Value arr( Json::arrayValue );
  for ( const auto &v : values )
    arr.append( v );
  out[key] = arr;
}

/// Shared preprocess-section parser: the manifest's global `preprocess`
/// object AND, since 9.0, the per-input `preprocess` override inside
/// `inputs[]` entries (identical closed vocabulary by construction).
ModelPreprocessContract parsePreprocessContract( const QJsonObject &preObj )
{
  ModelPreprocessContract pre;
  pre.normalize = preObj.value( QStringLiteral( "normalize" ) ).toString().toStdString();
  pre.mean = parseDoubleArray( preObj, QStringLiteral( "mean" ) );
  pre.stdv = parseDoubleArray( preObj, QStringLiteral( "std" ) );
  const double scale = preObj.value( QStringLiteral( "scale" ) ).toDouble( 1.0 );
  pre.scale = scale > 0.0 ? scale : 1.0;
  pre.offset = preObj.value( QStringLiteral( "offset" ) ).toDouble( 0.0 );
  pre.resize = preObj.value( QStringLiteral( "resize" ) ).toString().toStdString();
  pre.interpolation = preObj.value( QStringLiteral( "interpolation" ) ).toString().toStdString();
  pre.nodataPolicy = preObj.value( QStringLiteral( "nodata_policy" ) ).toString().toStdString();
  const QJsonValue clampMinVal = preObj.value( QStringLiteral( "clamp_min" ) );
  if ( clampMinVal.isDouble() )
    pre.clampMin = clampMinVal.toDouble();
  const QJsonValue clampMaxVal = preObj.value( QStringLiteral( "clamp_max" ) );
  if ( clampMaxVal.isDouble() )
    pre.clampMax = clampMaxVal.toDouble();
  const int padPx = preObj.value( QStringLiteral( "pad" ) ).toInt( 0 );
  pre.pad = padPx > 0 ? padPx : 0;
  return pre;
}

/// Parses one input object: the manifest v2 `input` section or, since v3,
/// one entry of the `inputs` array. Same keys for both: name, data_type,
/// dtype, layout, band_roles, width, height, temporal_length, temporal_collapse
/// and, since Platform 7.0, modality / alignment / missing_timestep; since
/// 9.0, the optional per-input `preprocess` override.
ModelInputContract parseModelInputContract( const QJsonObject &inputObj )
{
  ModelInputContract input;
  input.name = inputObj.value( QStringLiteral( "name" ) ).toString().toStdString();
  input.dataType = inputObj.value( QStringLiteral( "data_type" ) ).toString().toStdString();
  input.dtype = inputObj.value( QStringLiteral( "dtype" ) ).toString().toStdString();
  input.layout = inputObj.value( QStringLiteral( "layout" ) ).toString().toStdString();
  if ( input.layout.empty() )
    input.layout = "NCHW";
  input.bandRoles = parseStringArray( inputObj, QStringLiteral( "band_roles" ) );
  const int inW = inputObj.value( QStringLiteral( "width" ) ).toInt( 0 );
  const int inH = inputObj.value( QStringLiteral( "height" ) ).toInt( 0 );
  input.width = inW > 0 ? inW : 0;
  input.height = inH > 0 ? inH : 0;
  input.temporalLength = inputObj.value( QStringLiteral( "temporal_length" ) ).toInt( 0 );
  input.temporalCollapse = inputObj.value( QStringLiteral( "temporal_collapse" ) ).toString().toStdString();
  if ( input.temporalCollapse.empty() )
    input.temporalCollapse = "channels"; // documented default
  input.temporalDynamic = inputObj.value( QStringLiteral( "temporal_dynamic" ) ).toBool( false );
  // Platform 7.0 multimodal surface.
  input.modality = inputObj.value( QStringLiteral( "modality" ) ).toString().toStdString();
  input.alignment = inputObj.value( QStringLiteral( "alignment" ) ).toString().toStdString();
  input.missingTimestep = inputObj.value( QStringLiteral( "missing_timestep" ) ).toString().toStdString();
  // Platform 9.0 per-feed preprocessing override. Only an OBJECT declaration
  // counts (a wrong-typed key is left to the closed-vocabulary report — it
  // must not silently disable the global contract).
  if ( inputObj.value( QStringLiteral( "preprocess" ) ).isObject() )
  {
    input.preprocessDeclared = true;
    input.preprocess = parsePreprocessContract(
      inputObj.value( QStringLiteral( "preprocess" ) ).toObject() );
  }
  return input;
}

/// Platform 7.0 typed refusal of manifest keys outside the contract
/// vocabulary: a declared section is a CLOSED set — a key nobody reads is an
/// authoring error (the #646 failure class: a knob that silently does
/// nothing). Unknown keys never abort the scan; they surface as
/// InvalidManifest readiness through markInvalid, like every other contract
/// finding. @a section prefixes the reported key ("output.heads[2].foo").
///
/// Documented ANNOTATION keys ("note", "reference", vendor extensions with an
/// "x-" prefix) are legal in every section and never interpreted as contract
/// fields — they exist so authors can document manifests without inventing
/// knobs the runtime would silently ignore.
void collectUnknownKeys( const QJsonObject &obj, const std::vector<const char *> &allowed,
                         const std::string &section, std::vector<std::string> *out )
{
  for ( auto it = obj.begin(); it != obj.end(); ++it )
  {
    const std::string key = it.key().toStdString();
    bool known = key == "note" || key == "reference"
                   || ( key.size() >= 2 && key[0] == 'x' && key[1] == '-' );
    if ( !known )
    {
      for ( const char *a : allowed )
      {
        if ( key == a )
        {
          known = true;
          break;
        }
      }
    }
    if ( !known )
      out->push_back( section + key );
  }
}

ModelInfo parseManifest( const QJsonObject &obj, const std::string &source )
{
  ModelInfo info;
  info.name = obj.value( QStringLiteral( "name" ) ).toString().toStdString();
  info.task = obj.value( QStringLiteral( "task" ) ).toString().toStdString();
  info.inputType = obj.value( QStringLiteral( "input" ) ).toString().toStdString();
  info.outputType = obj.value( QStringLiteral( "output" ) ).toString().toStdString();
  info.framework = obj.value( QStringLiteral( "framework" ) ).toString().toStdString();
  if ( info.framework.empty() )
    info.framework = "onnx";
  info.path = obj.value( QStringLiteral( "path" ) ).toString().toStdString();
  info.gpu = obj.value( QStringLiteral( "gpu" ) ).toBool( false );
  const QJsonValue accuracy = obj.value( QStringLiteral( "accuracy" ) );
  info.accuracy = accuracy.isDouble() ? accuracy.toDouble() : -1.0;
  info.description = obj.value( QStringLiteral( "description" ) ).toString().toStdString();
  info.tags = parseStringArray( obj, QStringLiteral( "tags" ) );
  info.sourceManifest = source;

  // P1-8: parse-time type findings are DEFERRED (JSON access is only alive
  // here) and flushed right after the identity block — identity findings
  // always precede content findings in the rejection list.
  std::vector<std::string> p1_8DeferredFindings;

  // --- Platform 4.0 identity -------------------------------------------------
  info.id = obj.value( QStringLiteral( "id" ) ).toString().toStdString();
  info.modelVersion = obj.value( QStringLiteral( "model_version" ) ).toString().toStdString();
  info.license = obj.value( QStringLiteral( "license" ) ).toString().toStdString();
  info.source = obj.value( QStringLiteral( "source" ) ).toString().toStdString();

  // --- Manifest v2: artifact ------------------------------------------------
  const QJsonObject artifactObj = obj.value( QStringLiteral( "artifact" ) ).toObject();
  info.artifact.path = artifactObj.value( QStringLiteral( "path" ) ).toString().toStdString();
  if ( info.artifact.path.empty() )
    info.artifact.path = info.path; // legacy top-level path
  info.artifact.checksum = artifactObj.value( QStringLiteral( "checksum" ) ).toString().toStdString();
  const QJsonValue artifactSize = artifactObj.value( QStringLiteral( "size_bytes" ) );
  if ( artifactSize.isDouble() && artifactSize.toDouble() >= 0.0 )
  {
    const double declaredSize = artifactSize.toDouble();
    // static_cast<unsigned long long> of a finite double outside the integer's
    // domain is undefined behavior. The double conversion of ULLONG_MAX rounds
    // to 2^64, so reject >= that boundary BEFORE casting.
    const double ullMaxAsDouble = static_cast<double>( std::numeric_limits<unsigned long long>::max() );
    if ( !std::isfinite( declaredSize ) || declaredSize >= ullMaxAsDouble )
      p1_8DeferredFindings.push_back( "artifact.size_bytes must fit the unsigned 64-bit byte-count domain" );
    else
      info.artifact.sizeBytes = static_cast<unsigned long long>( declaredSize );
  }

  // --- Manifest v2/v3: input contract(s) --------------------------------------
  // v3: `inputs` is an array of input objects, parsed in declaration order.
  // v1/v2: the `input` object (or legacy string) fills inputs[0]. When BOTH
  // keys exist, `inputs` wins; the legacy single-input mirror always reflects
  // inputs[0] so v2 consumers (engine, tests) see no change.
  bool detConfDeclared = false; // output.detection.conf_threshold explicitly present
  const QJsonValue inputVal = obj.value( QStringLiteral( "input" ) );
  const QJsonValue inputsVal = obj.value( QStringLiteral( "inputs" ) );
  // Manifest-shape version (for manifest_version cross-checking): an `inputs`
  // array is the v3 shape, an `input` object the v2 shape, only legacy flat
  // fields the v1 shape.
  const bool inputsDeclaredAsArray = inputsVal.isArray();
  const bool inputDeclaredAsObject = inputVal.isObject();
  bool inputsMalformed = false; // declared but not a usable array-of-objects
  if ( inputsVal.isArray() )
  {
    for ( const auto &entry : inputsVal.toArray() )
    {
      if ( entry.isObject() )
        info.inputs.push_back( parseModelInputContract( entry.toObject() ) );
      else
        inputsMalformed = true;
    }
  }
  else if ( !inputsVal.isUndefined() && !inputsVal.isNull() )
  {
    inputsMalformed = true; // catalog-scan safety: wrong type must not crash the scan
  }
  if ( info.inputs.empty() && inputVal.isObject() )
    info.inputs.push_back( parseModelInputContract( inputVal.toObject() ) );
  if ( info.inputs.empty() && inputVal.isString() )
    info.inputs.push_back( ModelInputContract{} ); // v1 string form: default contract
  // Legacy flat band_roles next to the manifest root (v1/v2 fallback).
  if ( !info.inputs.empty() && info.inputs.front().bandRoles.empty() )
    info.inputs.front().bandRoles = parseStringArray( obj, QStringLiteral( "band_roles" ) );
  // Legacy single-input mirror: input = inputs.empty() ? default : inputs[0].
  info.input = info.inputs.empty() ? ModelInputContract{} : info.inputs.front();
  if ( info.inputType.empty() )
    info.inputType = info.input.dataType.empty() ? "raster" : info.input.dataType;
  info.supportedBandRoles = info.input.bandRoles;

  // --- Manifest v2: output contract -----------------------------------------
  const QJsonValue outputVal = obj.value( QStringLiteral( "output" ) );
  const QJsonObject outputObj = outputVal.isObject() ? outputVal.toObject() : QJsonObject();
  if ( outputVal.isObject() )
  {
    info.output.type = outputObj.value( QStringLiteral( "type" ) ).toString().toStdString();
    info.output.tensorNames = parseStringArray( outputObj, QStringLiteral( "tensor_names" ) );
    info.output.classes = parseStringArray( outputObj, QStringLiteral( "classes" ) );
    info.output.threshold = outputObj.value( QStringLiteral( "threshold" ) ).toDouble( -1.0 );
    info.output.uncertainty = outputObj.value( QStringLiteral( "uncertainty" ) ).toString().toStdString();
    if ( info.output.uncertainty.empty() )
      info.output.uncertainty = "none"; // documented default
    // Platform 4.0: raster-task output format + detection decode contract.
    info.output.format = outputObj.value( QStringLiteral( "format" ) ).toString().toStdString();
    const QJsonObject detectionObj = outputObj.value( QStringLiteral( "detection" ) ).toObject();
    if ( outputObj.contains( QStringLiteral( "detection" ) )
         && outputObj.value( QStringLiteral( "detection" ) ).isObject() )
    {
      info.output.detectionDeclared = true;
      auto &det = info.output.detection;
      det.layout = detectionObj.value( QStringLiteral( "layout" ) ).toString().toStdString();
      if ( det.layout.empty() )
        det.layout = "xywh_objectness";
      det.tensorLayout = detectionObj.value( QStringLiteral( "tensor_layout" ) ).toString().toStdString();
      if ( det.tensorLayout.empty() )
        det.tensorLayout = "auto";
      const double conf = detectionObj.value( QStringLiteral( "conf_threshold" ) ).toDouble( 0.25 );
      det.confThreshold = conf;
      detConfDeclared = detectionObj.contains( QStringLiteral( "conf_threshold" ) );
      const double iou = detectionObj.value( QStringLiteral( "nms_iou" ) ).toDouble( 0.45 );
      det.nmsIou = iou;
      det.maxDetections = detectionObj.value( QStringLiteral( "max_detections" ) ).toInt( 100000 );
      det.classes = parseStringArray( detectionObj, QStringLiteral( "classes" ) );
      // Detection classes default to the output-level classes list.
      if ( det.classes.empty() )
        det.classes = info.output.classes;
    }
    // Platform 7.0: typed heads[] — additive over the flat fields, which stay
    // the heads[0] mirror when heads are declared.
    const QJsonValue headsVal = outputObj.value( QStringLiteral( "heads" ) );
    if ( headsVal.isArray() )
    {
      info.output.headsDeclared = true;
      int headParseIndex = 0;
      for ( const auto &entry : headsVal.toArray() )
      {
        if ( !entry.isObject() )
        {
          p1_8DeferredFindings.push_back( "output.heads[" + std::to_string( headParseIndex )
                                           + "] must be an object" );
          ++headParseIndex;
          continue;
        }
        ++headParseIndex;
        const QJsonObject headObj = entry.toObject();
        ModelHeadContract head;
        head.name = headObj.value( QStringLiteral( "name" ) ).toString().toStdString();
        head.role = headObj.value( QStringLiteral( "role" ) ).toString().toStdString();
        head.layout = headObj.value( QStringLiteral( "layout" ) ).toString().toStdString();
        head.dtype = headObj.value( QStringLiteral( "dtype" ) ).toString().toStdString();
        head.classes = parseStringArray( headObj, QStringLiteral( "classes" ) );
        head.confidence = headObj.value( QStringLiteral( "confidence" ) ).toString().toStdString();
        if ( head.confidence.empty() )
          head.confidence = "probability"; // documented default
        info.output.heads.push_back( std::move( head ) );
      }
    }
  }
  if ( info.outputType.empty() )
    info.outputType = info.output.type;

  // --- Domain ---------------------------------------------------------------
  const QJsonObject domainObj = obj.value( QStringLiteral( "domain" ) ).toObject();
  info.sensors = domainObj.contains( QStringLiteral( "sensors" ) )
                   ? parseStringArray( domainObj, QStringLiteral( "sensors" ) )
                   : parseStringArray( obj, QStringLiteral( "sensors" ) );
  // Multimodal / temporal contract (goal §9): same domain-object-or-root
  // fallback vocabulary as sensors.
  info.modalities = domainObj.contains( QStringLiteral( "modalities" ) )
                      ? parseStringArray( domainObj, QStringLiteral( "modalities" ) )
                      : parseStringArray( obj, QStringLiteral( "modalities" ) );
  info.polarizations = domainObj.contains( QStringLiteral( "polarizations" ) )
                         ? parseStringArray( domainObj, QStringLiteral( "polarizations" ) )
                         : parseStringArray( obj, QStringLiteral( "polarizations" ) );
  info.temporalLength = domainObj.contains( QStringLiteral( "temporal_length" ) )
                          ? domainObj.value( QStringLiteral( "temporal_length" ) ).toInt()
                          : obj.value( QStringLiteral( "temporal_length" ) ).toInt();
  {
    const QString radiometric = domainObj.contains( QStringLiteral( "radiometric_state" ) )
                                  ? domainObj.value( QStringLiteral( "radiometric_state" ) ).toString()
                                  : obj.value( QStringLiteral( "radiometric_state" ) ).toString();
    info.radiometricState = radiometric.toStdString();
  }
  std::vector<double> resArr;
  if ( domainObj.contains( QStringLiteral( "resolution_range" ) ) )
    resArr = parseDoubleArray( domainObj, QStringLiteral( "resolution_range" ) );
  else
    resArr = parseDoubleArray( obj, QStringLiteral( "resolution_range" ) );
  if ( resArr.size() >= 2 )
  {
    info.minResolutionMeters = resArr.at( 0 );
    info.maxResolutionMeters = resArr.at( 1 );
  }

  // --- Platform 10.0: EO domain truth (`eo` section, additive) ----------------
  {
    const QJsonObject eoObj = obj.value( QStringLiteral( "eo" ) ).toObject();
    if ( !eoObj.isEmpty() )
    {
      info.eo.declared = true;
      const QJsonObject waves = eoObj.value( QStringLiteral( "wavelengths_nm" ) ).toObject();
      for ( auto it = waves.begin(); it != waves.end(); ++it )
      {
        const QJsonArray window = it.value().toArray();
        if ( window.size() != 2 )
          continue; // flagged by validateEo below
        ModelWavelengthWindowNm w;
        w.minNm = window.at( 0 ).toDouble( -1.0 );
        w.maxNm = window.at( 1 ).toDouble( -1.0 );
        info.eo.wavelengthsNm[it.key().toLower().toStdString()] = w;
      }
      const QJsonObject calib = eoObj.value( QStringLiteral( "calibration" ) ).toObject();
      info.eo.calibrationState = calib.value( QStringLiteral( "state" ) ).toString().toStdString();
      info.eo.calibrationEnforced = calib.value( QStringLiteral( "enforced" ) ).toBool( false );
      info.eo.crsFamily = eoObj.value( QStringLiteral( "grid" ) ).toObject()
                            .value( QStringLiteral( "crs_family" ) )
                            .toString()
                            .toStdString();
    }
  }

  // --- Manifest v2: preprocess ----------------------------------------------
  info.preprocess = parsePreprocessContract( obj.value( QStringLiteral( "preprocess" ) ).toObject() );

  // --- Manifest v2: tiling ---------------------------------------------------
  const QJsonObject tilingObj = obj.value( QStringLiteral( "tiling" ) ).toObject();
  if ( tilingObj.contains( QStringLiteral( "supported" ) ) )
    info.tiling.supported = tilingObj.value( QStringLiteral( "supported" ) ).toBool( true );
  const int tileSize = tilingObj.value( QStringLiteral( "tile_size" ) ).toInt( 0 );
  info.tiling.tileSize = tileSize > 0 ? tileSize : 0;
  const int overlap = tilingObj.value( QStringLiteral( "overlap" ) ).toInt( 0 );
  info.tiling.overlap = overlap > 0 ? overlap : 0;
  const int halo = tilingObj.value( QStringLiteral( "halo" ) ).toInt( 0 );
  info.tiling.halo = halo > 0 ? halo : 0;
  const int batch = tilingObj.value( QStringLiteral( "batch_size" ) ).toInt( 1 );
  info.tiling.batchSize = std::clamp( batch, 1, 64 );
  // Platform 7.0: valid-coverage gate (0 = historical all-nodata-only skip).
  const QJsonValue coverageVal = tilingObj.value( QStringLiteral( "min_valid_coverage" ) );
  if ( coverageVal.isDouble() )
    info.tiling.minValidCoverage = coverageVal.toDouble();
  // Platform 9.0 (M5): tile output blending vocabulary.
  info.tiling.blend = tilingObj.value( QStringLiteral( "blend" ) ).toString().toStdString();

  // --- Manifest v2: postprocess ----------------------------------------------
  const QJsonObject postObj = obj.value( QStringLiteral( "postprocess" ) ).toObject();
  info.postprocess.nms = postObj.value( QStringLiteral( "nms" ) ).toBool( false );
  info.postprocess.maskThreshold = postObj.value( QStringLiteral( "mask_threshold" ) ).toDouble( -1.0 );
  info.postprocess.polygonize = postObj.value( QStringLiteral( "polygonize" ) ).toBool( false );
  // Platform 8.0 WP-E: product-class remap for Labels products (model class
  // i → product class mapping[i]; absent = identity).
  // P1-8: declared-but-wrong TYPE is a typed refusal, never a silent drop
  // (the #646 class), and non-integer elements report their DECLARED token —
  // a string element used to collapse to -1 and surface as a bogus
  // negative-value finding.
  {
    const QJsonValue mappingVal = postObj.value( QStringLiteral( "class_mapping" ) );
    if ( mappingVal.isArray() )
    {
      int elementIndex = 0;
      for ( const auto &v : mappingVal.toArray() )
      {
        const std::string indexText = std::to_string( elementIndex++ );
        const bool integralNumber = v.isDouble() && v.toInt( -1 ) == v.toDouble();
        if ( !integralNumber )
        {
          std::string declaredToken;
          if ( v.isString() )
            declaredToken = "'" + v.toString().toStdString() + "'";
          else if ( v.isDouble() )
            declaredToken = QString::number( v.toDouble(), 'g', 15 ).toStdString();
          else if ( v.isBool() )
            declaredToken = v.toBool() ? "true" : "false";
          else
            declaredToken = "<" + std::to_string( static_cast<int>( v.type() ) ) + ">";
          p1_8DeferredFindings.push_back(
            "postprocess.class_mapping element " + indexText + " must be an integer (declared "
              + declaredToken + ")" );
          continue;
        }
        info.postprocess.classMapping.push_back( v.toInt() );
      }
    }
    else if ( !mappingVal.isUndefined() && !mappingVal.isNull() )
    {
      std::string declaredType = "<" + std::to_string( static_cast<int>( mappingVal.type() ) ) + ">";
      if ( mappingVal.isString() )
        declaredType = "string";
      else if ( mappingVal.isBool() )
        declaredType = "bool";
      else if ( mappingVal.isObject() )
        declaredType = "object";
      p1_8DeferredFindings.push_back( "postprocess.class_mapping must be an array of integers "
                                     "(declared " + declaredType + ")" );
    }
  }
  const double simplify = postObj.value( QStringLiteral( "simplify" ) ).toDouble( 0.0 );
  info.postprocess.simplify = simplify > 0.0 ? simplify : 0.0;
  // Platform 10.0: probability calibration temperature + morphology cleanup.
  const QJsonValue calibVal = postObj.value( QStringLiteral( "calibration_temperature" ) );
  if ( calibVal.isDouble() )
    info.postprocess.calibrationTemperature = calibVal.toDouble();
  info.postprocess.morphology = postObj.value( QStringLiteral( "morphology" ) ).toString().toStdString();
  info.postprocess.morphologyKernelPx = postObj.value( QStringLiteral( "morphology_kernel_px" ) ).toInt( 3 );

  // --- Runtime (v2 nested wins over legacy flat) ------------------------------
  const QJsonObject runtimeObj = obj.value( QStringLiteral( "runtime" ) ).toObject();
  info.runtime.gpu = runtimeObj.contains( QStringLiteral( "gpu" ) )
                       ? runtimeObj.value( QStringLiteral( "gpu" ) ).toBool( info.gpu )
                       : info.gpu;
  info.runtime.cpuFallback = runtimeObj.value( QStringLiteral( "cpu_fallback" ) ).toBool(
    obj.value( QStringLiteral( "cpu_fallback" ) ).toBool( true ) );
  info.runtime.estimatedRamMb = std::max( 0, runtimeObj.value( QStringLiteral( "estimated_ram_mb" ) ).toInt(
    obj.value( QStringLiteral( "estimated_ram_mb" ) ).toInt( 0 ) ) );
  info.runtime.estimatedVramMb = std::max( 0, runtimeObj.value( QStringLiteral( "estimated_vram_mb" ) ).toInt(
    obj.value( QStringLiteral( "estimated_vram_mb" ) ).toInt( 0 ) ) );
  // Platform 4.0 device token; validated at acquire time (registry knows the
  // backend traits), so a bad token fails the run, not the catalog scan.
  info.runtime.device = runtimeObj.value( QStringLiteral( "device" ) ).toString().toStdString();
  // Platform 7.0: external provider connection (framework "http"/"python").
  const QJsonObject providerObj = runtimeObj.value( QStringLiteral( "provider" ) ).toObject();
  info.runtime.provider.url = providerObj.value( QStringLiteral( "url" ) ).toString().toStdString();
  info.runtime.provider.workerScript =
    providerObj.value( QStringLiteral( "worker_script" ) ).toString().toStdString();
  info.runtime.provider.interpreter =
    providerObj.value( QStringLiteral( "interpreter" ) ).toString().toStdString();
  // R35-T02 (WP05): typed provider knobs — a wrong-typed, negative,
  // non-integral or out-of-int-range value must REJECT the manifest naming
  // the field path, never silently become the default knob (the pre-fix
  // toInt(default) accepted "30000"/true/1.5/1e12 as the default). Missing
  // and null keep the documented default; 0 keeps its "provider default"
  // meaning (model_catalog.h), so historical manifests register unchanged.
  // Findings are deferred like every parse-site finding (P1-8 order
  // contract: identity findings precede content findings).
  {
    const auto typedProviderKnob =
      [ &p1_8DeferredFindings ]( const QJsonObject &section, const char *key, const char *field,
                                 double defaultValue, double *out ) -> bool {
      *out = defaultValue;
      const QJsonValue value = section.value( QLatin1String( key ) );
      if ( value.isUndefined() || value.isNull() )
        return true; // not declared → documented default
      if ( !value.isDouble() )
      {
        // Name the declared token honestly (P1-8 idiom, e.g. manifest_version)
        // so an author who wrote "30000" learns it was read as a string.
        std::string declaredToken = "a non-number";
        if ( value.isString() )
          declaredToken = "the string '" + value.toString().toStdString() + "'";
        else if ( value.isBool() )
          declaredToken = value.toBool() ? "the bool true" : "the bool false";
        else if ( value.isArray() )
          declaredToken = "an array";
        else if ( value.isObject() )
          declaredToken = "an object";
        p1_8DeferredFindings.push_back( std::string( field )
                                          + " must be a whole number (declared " + declaredToken
                                          + ")" );
        return false;
      }
      const double declared = value.toDouble();
      const double intMax = static_cast<double>( std::numeric_limits<int>::max() );
      if ( !std::isfinite( declared ) || declared != std::floor( declared ) || declared < 0.0
           || declared > intMax )
      {
        p1_8DeferredFindings.push_back(
          std::string( field ) + " must be a whole number in 0.."
            + std::to_string( std::numeric_limits<int>::max() ) + ", got "
            + QString::number( declared, 'g', 15 ).toStdString() );
        return false;
      }
      *out = declared;
      return true;
    };
    double timeoutKnob = 30000.0;
    double bodyKnob = 256.0;
    if ( typedProviderKnob( providerObj, "timeout_ms", "runtime.provider.timeout_ms", 30000.0,
                            &timeoutKnob ) )
      info.runtime.provider.timeoutMs = static_cast<int>( timeoutKnob );
    if ( typedProviderKnob( providerObj, "max_body_mb", "runtime.provider.max_body_mb", 256.0,
                            &bodyKnob ) )
      info.runtime.provider.maxBodyMb = static_cast<long>( bodyKnob );
  }
  // Ordered provider fallback chain (validated in the contract-sanity block
  // below; registration is checked at acquire so a not-built provider
  // degrades to a recorded attempt, not a broken scan).
  if ( const QJsonValue fbVal = runtimeObj.value( QStringLiteral( "framework_fallback" ) ); fbVal.isArray() )
  {
    for ( const auto &v : fbVal.toArray() )
      info.runtime.frameworkFallback.push_back( v.toString().toStdString() );
  }

  // Tiling support flag: nested tiling.supported, legacy supports_tiling, in that order.
  info.supportsTiling = runtimeObj.contains( QStringLiteral( "supports_tiling" ) )
                          ? runtimeObj.value( QStringLiteral( "supports_tiling" ) ).toBool(
                              obj.value( QStringLiteral( "supports_tiling" ) ).toBool( true ) )
                          : info.tiling.supported;
  info.tiling.supported = info.supportsTiling;

  // Legacy flat mirrors (single parse point above keeps these consistent).
  info.gpu = info.runtime.gpu;
  info.cpuFallback = info.runtime.cpuFallback;
  info.estimatedVramMb = info.runtime.estimatedVramMb;
  info.path = info.artifact.path;

  // --- Contract sanity (InvalidManifest reasons) ------------------------------
  auto markInvalid = [&info]( std::string reason ) {
    info.readiness = ModelReadiness::InvalidManifest;
    // P1-8 error contract, assembled at THIS one exit (never re-spliced per
    // call site): every finding carries the manifest path, the field name
    // and the expected/actual values the individual site provides.
    if ( !info.sourceManifest.empty() )
      reason = info.sourceManifest + ": " + reason;
    // APPEND, don't replace: a manifest with several declared-but-unexecuted
    // knobs must report every one of them (the last-wins behavior hid all
    // but the final finding).
    if ( info.readinessReason.empty() )
      info.readinessReason = std::move( reason );
    else
      info.readinessReason += "; " + reason;
  };
  // F-S-operators-framework-02-01/02-03/02-04 (#2159): the preprocess and eo
  // blocks were parsed BEFORE this collector existed, so malformed values
  // were silently coerced or dropped. Validate the raw declarations here so
  // they ride the same InvalidManifest path as every other contract finding.
  {
    const QJsonObject preObj = obj.value( QStringLiteral( "preprocess" ) ).toObject();
    // EN-09-F06: a mistyped preprocess declaration used to be silently
    // coerced to defaults — "preprocess":"mean_std" (a string) parsed as an
    // EMPTY contract, {"normalize":123} as an unset normalize,
    // {"resize":true} as an unset resize and {"offset":"0.1"} as offset 0.
    // Validate the raw declarations here so each rides the same
    // InvalidManifest path as every other contract finding.
    const auto declaredTokenOf = []( const QJsonValue &value ) {
      std::string token = value.toVariant().toString().toStdString();
      return token.empty() ? std::string( "<non-scalar>" ) : token;
    };
    const auto checkStringField = [ &markInvalid, &declaredTokenOf ](
                                      const QJsonObject &section, const char *key,
                                      const std::string &field ) {
      const QJsonValue v = section.value( QLatin1String( key ) );
      if ( !v.isUndefined() && !v.isNull() && !v.isString() )
        markInvalid( field + " must be a string (declared " + declaredTokenOf( v ) + ")" );
    };
    const auto checkNumberField = [ &markInvalid, &declaredTokenOf ](
                                      const QJsonObject &section, const char *key,
                                      const std::string &field ) {
      const QJsonValue v = section.value( QLatin1String( key ) );
      if ( !v.isUndefined() && !v.isNull() && !v.isDouble() )
        markInvalid( field + " must be a number (declared " + declaredTokenOf( v ) + ")" );
    };
    const QJsonValue preVal = obj.value( QStringLiteral( "preprocess" ) );
    if ( !preVal.isUndefined() && !preVal.isNull() )
    {
      if ( !preVal.isObject() )
        markInvalid( "preprocess must be an object (declared "
                     + declaredTokenOf( preVal ) + ")" );
      else
      {
        checkStringField( preVal.toObject(), "normalize", "preprocess.normalize" );
        checkStringField( preVal.toObject(), "resize", "preprocess.resize" );
        checkNumberField( preVal.toObject(), "offset", "preprocess.offset" );
      }
    }
    const QJsonValue scaleVal = preObj.value( QStringLiteral( "scale" ) );
    // Explicit null keeps the documented "absent" semantics (typedProviderKnob
    // in this file): only a PRESENT, non-null, non-positive-or-mistyped value
    // is a finding.
    if ( !scaleVal.isUndefined() && !scaleVal.isNull()
         && ( !scaleVal.isDouble() || scaleVal.toDouble() <= 0.0 ) )
      markInvalid( "preprocess.scale must be a positive number (declared as "
                   + scaleVal.toVariant().toString().toStdString() + ")" );

    // parseDoubleArray historically dropped non-numeric elements while keeping
    // the remaining channels, turning a malformed per-channel declaration into
    // a shorter (sometimes still length-matching) vector. Validate the raw
    // array here so the malformed element is a manifest finding instead.
    const auto checkNumericArray = [ &markInvalid ]( const QJsonObject &section, const QString &key,
                                                     const std::string &field ) {
      const QJsonValue arrayValue = section.value( key );
      if ( arrayValue.isArray() )
      {
        int elementIndex = 0;
        for ( const auto &element : arrayValue.toArray() )
        {
          if ( !element.isDouble() )
          {
            std::string declaredToken = element.toVariant().toString().toStdString();
            if ( declaredToken.empty() )
              declaredToken = "<non-number>";
            markInvalid( field + " element " + std::to_string( elementIndex )
                         + " must be a number (declared '" + declaredToken + "')" );
          }
          ++elementIndex;
        }
      }
      else if ( !arrayValue.isUndefined() && !arrayValue.isNull() && !arrayValue.isDouble() )
      {
        markInvalid( field + " must be a number or an array of numbers" );
      }
    };
    checkNumericArray( preObj, QStringLiteral( "mean" ), "preprocess.mean" );
    checkNumericArray( preObj, QStringLiteral( "std" ), "preprocess.std" );
    if ( inputsVal.isArray() )
    {
      int inputIndex = 0;
      for ( const auto &inputEntry : inputsVal.toArray() )
      {
        if ( inputEntry.isObject() )
        {
          const QJsonObject inputObject = inputEntry.toObject();
          const QJsonValue inputPre = inputObject.value( QStringLiteral( "preprocess" ) );
          if ( inputPre.isObject() )
          {
            const std::string prefix = "inputs[" + std::to_string( inputIndex ) + "].preprocess.";
            checkNumericArray( inputPre.toObject(), QStringLiteral( "mean" ), prefix + "mean" );
            checkNumericArray( inputPre.toObject(), QStringLiteral( "std" ), prefix + "std" );
            checkStringField( inputPre.toObject(), "normalize", prefix + "normalize" );
            checkStringField( inputPre.toObject(), "resize", prefix + "resize" );
            checkNumberField( inputPre.toObject(), "offset", prefix + "offset" );
          }
          else if ( !inputPre.isUndefined() && !inputPre.isNull() )
          {
            // EN-09-F06: parseModelInputContract only honors an OBJECT
            // per-input preprocess — a mistyped override must not silently
            // disable the global contract.
            markInvalid( "inputs[" + std::to_string( inputIndex )
                         + "].preprocess must be an object (declared "
                         + declaredTokenOf( inputPre ) + ")" );
          }
        }
        ++inputIndex;
      }
    }
    if ( domainObj.contains( QStringLiteral( "resolution_range" ) ) )
      checkNumericArray( domainObj, QStringLiteral( "resolution_range" ), "domain.resolution_range" );
    else
      checkNumericArray( obj, QStringLiteral( "resolution_range" ), "resolution_range" );

    const QJsonObject eoObj = obj.value( QStringLiteral( "eo" ) ).toObject();
    const QJsonObject waves = eoObj.value( QStringLiteral( "wavelengths_nm" ) ).toObject();
    for ( auto it = waves.begin(); it != waves.end(); ++it )
    {
      const QJsonArray window = it.value().toArray();
      const bool pair = window.size() == 2 && window.at( 0 ).isDouble()
                        && window.at( 1 ).isDouble();
      if ( !pair )
        markInvalid( "eo.wavelengths_nm." + it.key().toStdString()
                     + " must be a [min,max] number pair" );
    }
    const QJsonValue calibVal = eoObj.value( QStringLiteral( "calibration" ) );
    if ( !calibVal.isUndefined() && !calibVal.isNull() )
    {
      if ( !calibVal.isObject() )
        markInvalid( "eo.calibration must be an object" );
      else
      {
        const QJsonObject calib = calibVal.toObject();
        if ( calib.contains( QStringLiteral( "enforced" ) )
             && !calib.value( QStringLiteral( "enforced" ) ).isBool() )
          markInvalid( "eo.calibration.enforced must be a boolean" );
        if ( calib.contains( QStringLiteral( "state" ) )
             && !calib.value( QStringLiteral( "state" ) ).isString() )
          markInvalid( "eo.calibration.state must be a string" );
      }
    }
    const QJsonValue gridVal = eoObj.value( QStringLiteral( "grid" ) );
    if ( !gridVal.isUndefined() && !gridVal.isNull() && !gridVal.isObject() )
      markInvalid( "eo.grid must be an object" );
  }

  // Platform 4.0 manifest_version: declared values must be 1..6 and must
  // agree with the manifest's actual shape — a declared version is a
  // contract claim, and a wrong claim means the author expects different
  // parsing semantics than the shape delivers.
  // P1-8 ORDER CONTRACT: identity checks (manifest_version + shape claim)
  // run BEFORE any content check (package/aux, vocabulary, bounds), so a
  // rejection list always opens with the identity finding.
  {
    const QJsonValue declaredVersion = obj.value( QStringLiteral( "manifest_version" ) );
    if ( declaredVersion.isDouble() )
    {
      // Report the DECLARED token honestly: a non-integral value (5.5) must
      // never surface as a silently-defaulted 0.
      const double declared = declaredVersion.toDouble();
      const int v = declaredVersion.toInt();
      if ( v < 1 || v > 6 )
        markInvalid( "manifest_version "
                       + QString::number( declared, 'g', 15 ).toStdString()
                       + " is unsupported (1..6)" );
      else
        info.manifestVersion = v;
    }
    else if ( !declaredVersion.isNull() && !declaredVersion.isUndefined() )
    {
      std::string declaredToken = "<" + std::to_string( static_cast<int>( declaredVersion.type() ) ) + ">";
      if ( declaredVersion.isString() )
        declaredToken = "'" + declaredVersion.toString().toStdString() + "'";
      markInvalid( "manifest_version must be an integer (1..6) (declared " + declaredToken + ")" );
    }
    int shapeVersion = 1;
    if ( inputsDeclaredAsArray )
      shapeVersion = 3;
    else if ( inputDeclaredAsObject )
      shapeVersion = 2;
    // Version 4 is the v3 shape plus the 4.0 vocabulary (identity fields,
    // output.format / output.detection) - it validates against shape 3.
    // Version 5 is the 7.0 vocabulary (multimodal inputs, typed heads,
    // provider contracts) on the same v3 shape.
    // Version 6 is the Platform 10.0 EO surface (eo domain truth section) on
    // the same v3 shape.
    const int effectiveDeclared =
      ( info.manifestVersion >= 4 && info.manifestVersion <= 6 ) ? 3 : info.manifestVersion;
    if ( effectiveDeclared > 0 && effectiveDeclared != shapeVersion )
      markInvalid( "declared manifest_version " + std::to_string( info.manifestVersion )
                   + " but the manifest shape is version " + std::to_string( shapeVersion )
                   + ( shapeVersion == 3 ? " ('inputs' array)" : shapeVersion == 2 ? " ('input' object)"
                                                                                   : " (legacy flat fields)" ) );
  }

  // P1-8 order contract: the deferred parse-time findings flush here — after
  // identity, before any content check emits its own finding.
  for ( std::string &deferred : p1_8DeferredFindings )
    markInvalid( std::move( deferred ) );
  p1_8DeferredFindings.clear();

  // --- Platform 9.0 (M7): package identity -------------------------------------
  // `package.aux_files[]`: auxiliary files (class ontology, preprocess config,
  // label maps) that travel WITH the weights and are digest-bound like them.
  const QJsonObject packageObj = obj.value( QStringLiteral( "package" ) ).toObject();
  if ( obj.contains( QStringLiteral( "package" ) ) )
  {
    info.auxFilesDeclared = true;
    const QJsonValue auxVal = packageObj.value( QStringLiteral( "aux_files" ) );
    if ( auxVal.isArray() )
    {
      for ( const auto &entry : auxVal.toArray() )
      {
        if ( !entry.isObject() )
        {
          markInvalid( "package.aux_files entry is not an object" );
          continue;
        }
        const QJsonObject auxObj = entry.toObject();
        ModelAuxFileContract aux;
        aux.path = auxObj.value( QStringLiteral( "path" ) ).toString().toStdString();
        aux.role = auxObj.value( QStringLiteral( "role" ) ).toString().toStdString();
        aux.checksum = auxObj.value( QStringLiteral( "checksum" ) ).toString().toStdString();
        const QJsonValue auxSize = auxObj.value( QStringLiteral( "size_bytes" ) );
        if ( auxSize.isDouble() && auxSize.toDouble() >= 0.0 )
        {
          const double declaredSize = auxSize.toDouble();
          const double ullMaxAsDouble = static_cast<double>( std::numeric_limits<unsigned long long>::max() );
          if ( !std::isfinite( declaredSize ) || declaredSize >= ullMaxAsDouble )
            markInvalid( "package.aux_files entry '" + aux.path
                         + "' size_bytes must fit the unsigned 64-bit byte-count domain" );
          else
            aux.sizeBytes = static_cast<unsigned long long>( declaredSize );
        }
        if ( aux.path.empty() )
          markInvalid( "package.aux_files entry declares no path" );
        if ( aux.role.empty() )
          markInvalid( "package.aux_files entry '" + aux.path + "' declares no role" );
        if ( !aux.checksum.empty() && !isSha256Hex( normalizedChecksum( aux.checksum ).toStdString() ) )
          markInvalid( "package.aux_files entry '" + aux.path
                         + "' declares a checksum that is not a valid SHA-256 hex digest" );
        info.auxFiles.push_back( std::move( aux ) );
      }
    }
    else if ( !auxVal.isUndefined() && !auxVal.isNull() )
    {
      markInvalid( "package.aux_files must be an array" );
    }
  }

  // --- Platform 7.0: closed-vocabulary key check -----------------------------
  // Every declared section is a closed set; a key nobody reads is refused
  // (typed refusal), never silently ignored. Derived OUTPUT projections
  // (inspect()/toJson surface: readiness, digests, the inputs[0] mirror) are
  // accepted at the root and deliberately ignored on load — they describe
  // catalog state, not contract intent, and re-registering an inspected
  // manifest must keep working.
  {
    std::vector<std::string> unknown;
    collectUnknownKeys( obj,
                        { "name", "task", "input", "output", "framework", "path", "gpu", "accuracy",
                          "description", "tags", "id", "model_version", "license", "source",
                          "manifest_version", "artifact", "inputs", "preprocess", "tiling",
                          "postprocess", "runtime", "domain", "sensors", "band_roles", "modalities",
                          "polarizations", "temporal_length", "radiometric_state", "resolution_range",
                          "cpu_fallback", "estimated_ram_mb", "estimated_vram_mb", "supports_tiling",
                          "package",
                          // Model ensemble surface
                          "ensemble",
                          // Platform 10.0 EO domain truth section
                          "eo",
                          // legacy freeform version string superseded by
                          // model_version (historically ignored; kept legal)
                          "version",
                          // derived output projections (ignored by design;
                          // re-registering an inspected/toJson manifest must
                          // keep working)
                          "readiness", "readiness_reason", "resolved_artifact_path",
                          "content_digest", "input_contract", "output_contract",
                          "task_canonical",
                          "sourceManifest" },
                        "", &unknown );
    if ( inputVal.isObject() )
      collectUnknownKeys( inputVal.toObject(),
                          { "name", "data_type", "dtype", "layout", "band_roles", "width", "height",
                            "temporal_length", "temporal_collapse", "temporal_dynamic", "modality",
                            "alignment", "missing_timestep", "preprocess" },
                          "input.", &unknown );
    if ( inputsVal.isArray() )
    {
      int index = 0;
      for ( const auto &entry : inputsVal.toArray() )
      {
        if ( entry.isObject() )
        {
          const QJsonObject entryObj = entry.toObject();
          collectUnknownKeys( entryObj,
                              { "name", "data_type", "dtype", "layout", "band_roles", "width",
                                "height", "temporal_length", "temporal_collapse", "temporal_dynamic",
                                "modality", "alignment", "missing_timestep", "preprocess" },
                              "inputs[" + std::to_string( index ) + "].", &unknown );
          // Platform 9.0 (M3): the per-input preprocess override is itself a
          // closed vocabulary — a typo inside the override must fail the
          // manifest exactly like a typo in the global section.
          if ( entryObj.value( QStringLiteral( "preprocess" ) ).isObject() )
            collectUnknownKeys(
              entryObj.value( QStringLiteral( "preprocess" ) ).toObject(),
              { "normalize", "mean", "std", "scale", "resize", "interpolation",
                "nodata_policy", "clamp_min", "clamp_max", "pad", "offset" },
              "inputs[" + std::to_string( index ) + "].preprocess.", &unknown );
        }
        ++index;
      }
    }
    if ( outputVal.isObject() )
    {
      collectUnknownKeys( outputObj,
                          { "type", "tensor_names", "classes", "threshold", "uncertainty", "format",
                            "detection", "heads" },
                          "output.", &unknown );
      if ( outputObj.contains( QStringLiteral( "detection" ) )
           && outputObj.value( QStringLiteral( "detection" ) ).isObject() )
        collectUnknownKeys( outputObj.value( QStringLiteral( "detection" ) ).toObject(),
                            { "layout", "tensor_layout", "conf_threshold", "nms_iou",
                              "max_detections", "classes" },
                            "output.detection.", &unknown );
      const QJsonValue headsVal = outputObj.value( QStringLiteral( "heads" ) );
      if ( headsVal.isArray() )
      {
        int headIndex = 0;
        for ( const auto &entry : headsVal.toArray() )
        {
          if ( entry.isObject() )
            collectUnknownKeys( entry.toObject(),
                                { "name", "role", "layout", "dtype", "classes", "confidence" },
                                "output.heads[" + std::to_string( headIndex ) + "].", &unknown );
          ++headIndex;
        }
      }
    }
    collectUnknownKeys( obj.value( QStringLiteral( "preprocess" ) ).toObject(),
                        { "normalize", "mean", "std", "scale", "resize", "interpolation",
                          "nodata_policy", "clamp_min", "clamp_max", "pad", "offset" },
                        "preprocess.", &unknown );
    collectUnknownKeys( tilingObj,
                        { "supported", "tile_size", "overlap", "halo", "batch_size",
                          "min_valid_coverage", "blend" },
                        "tiling.", &unknown );
    collectUnknownKeys( postObj, { "nms", "mask_threshold", "polygonize", "simplify",
                                    "class_mapping", "calibration_temperature", "morphology",
                                    "morphology_kernel_px" },
                        "postprocess.", &unknown );
    collectUnknownKeys( runtimeObj,
                        { "gpu", "cpu_fallback", "estimated_ram_mb", "estimated_vram_mb", "device",
                          "provider", "supports_tiling", "framework_fallback" },
                        "runtime.", &unknown );
    collectUnknownKeys( obj.value( QStringLiteral( "ensemble" ) ).toObject(),
                        { "members", "combination", "uncertainty", "detection",
                          "max_concurrent_members", "staging_compression" },
                        "ensemble.", &unknown );
    if ( obj.contains( QStringLiteral( "ensemble" ) )
         && obj.value( QStringLiteral( "ensemble" ) ).toObject()
              .contains( QStringLiteral( "detection" ) ) )
      collectUnknownKeys( obj.value( QStringLiteral( "ensemble" ) ).toObject()
                            .value( QStringLiteral( "detection" ) ).toObject(),
                          { "iou_threshold", "skip_box_threshold" },
                          "ensemble.detection.", &unknown );
    if ( runtimeObj.contains( QStringLiteral( "provider" ) )
         && runtimeObj.value( QStringLiteral( "provider" ) ).isObject() )
      collectUnknownKeys( runtimeObj.value( QStringLiteral( "provider" ) ).toObject(),
                          { "url", "worker_script", "interpreter", "timeout_ms", "max_body_mb" },
                          "runtime.provider.", &unknown );
    collectUnknownKeys( obj.value( QStringLiteral( "artifact" ) ).toObject(),
                        { "path", "checksum", "size_bytes" }, "artifact.", &unknown );
    // Platform 9.0 (M7): the package section and its aux_files entries are a
    // closed vocabulary too — a typo'd key must fail the manifest, never sit
    // silently unverified.
    if ( obj.contains( QStringLiteral( "package" ) ) )
    {
      collectUnknownKeys( packageObj, { "aux_files" }, "package.", &unknown );
      const QJsonValue auxVal = packageObj.value( QStringLiteral( "aux_files" ) );
      if ( auxVal.isArray() )
      {
        int auxIndex = 0;
        for ( const auto &entry : auxVal.toArray() )
        {
          if ( entry.isObject() )
            collectUnknownKeys( entry.toObject(),
                                { "path", "role", "checksum", "size_bytes" },
                                "package.aux_files[" + std::to_string( auxIndex ) + "].",
                                &unknown );
          ++auxIndex;
        }
      }
    }
    if ( obj.contains( QStringLiteral( "domain" ) ) )
      collectUnknownKeys( domainObj,
                          { "sensors", "modalities", "polarizations", "temporal_length",
                            "radiometric_state", "resolution_range" },
                          "domain.", &unknown );
    if ( obj.contains( QStringLiteral( "eo" ) ) )
    {
      collectUnknownKeys( obj.value( QStringLiteral( "eo" ) ).toObject(),
                          { "wavelengths_nm", "calibration", "grid" },
                          "eo.", &unknown );
      collectUnknownKeys( obj.value( QStringLiteral( "eo" ) ).toObject()
                            .value( QStringLiteral( "calibration" ) )
                            .toObject(),
                          { "state", "enforced" },
                          "eo.calibration.", &unknown );
      collectUnknownKeys( obj.value( QStringLiteral( "eo" ) ).toObject()
                            .value( QStringLiteral( "grid" ) )
                            .toObject(),
                          { "crs_family" },
                          "eo.grid.", &unknown );
    }
    for ( const std::string &key : unknown )
      markInvalid( "unknown key '" + key + "' is not part of the manifest contract - "
                   "declare it where it belongs or remove it (unsupported keys are never ignored)" );
  }

  // --- Platform 7.0: new-field vocabulary -------------------------------------
  for ( const ModelInputContract &in : info.inputs )
  {
    const std::string inputWhy = in.validate();
    if ( !inputWhy.empty() )
      markInvalid( ( in.name.empty() ? std::string( "input" ) : "input '" + in.name + "'" )
                     + ": " + inputWhy );
  }
  if ( info.output.headsDeclared && info.output.heads.empty() )
    markInvalid( "output.heads is declared but empty - declare at least one head or remove the key" );
  if ( info.output.headsDeclared )
  {
    std::vector<std::string> seenHeadNames;
    for ( const ModelHeadContract &head : info.output.heads )
    {
      const std::string headWhy = head.validate();
      if ( !headWhy.empty() )
        markInvalid( "output.heads" + ( head.name.empty() ? std::string( "" )
                                                          : "('" + head.name + "')" )
                       + ": " + headWhy );
      if ( !head.name.empty() )
      {
        if ( std::find( seenHeadNames.begin(), seenHeadNames.end(), head.name )
             != seenHeadNames.end() )
          markInvalid( "output.heads declares duplicate name '" + head.name
                       + "' - head names must be unique" );
        seenHeadNames.push_back( head.name );
      }
      if ( head.role == "detection" && !info.output.detectionDeclared )
        markInvalid( "output.heads role 'detection' requires the output.detection decode contract" );
      // #646 discipline: heads[].dtype is a declared knob — an unknown token is
      // a manifest error at registration, never a value the runtime guesses.
      // The vocabulary mirrors the runtime TensorDType tokens (tensor_blob.h);
      // the catalog stays backend-agnostic (no OpenCV include) by spelling the
      // closed set here. Enforcement of a DECLARED dtype at the provider
      // boundary stays where the bytes are (provider_wire / TensorBlob).
      if ( !head.dtype.empty() && head.dtype != "float32" && head.dtype != "float64"
           && head.dtype != "float16" && head.dtype != "int32" && head.dtype != "int64"
           && head.dtype != "uint8" && head.dtype != "int8" )
        markInvalid( "output.heads" + ( head.name.empty() ? std::string( "" )
                                                          : "('" + head.name + "')" )
                       + ".dtype '" + head.dtype
                       + "' is unsupported (supported: float32, float64, float16, int32, "
                         "int64, uint8, int8)");
    }
    // The flat single-head surface stays the heads[0] mirror: a tensor_names
    // list that contradicts heads[0].name means the two vocabularies disagree.
    if ( !info.output.heads.empty() && !info.output.heads.front().name.empty()
         && !info.output.tensorNames.empty() && info.output.tensorNames.front()
                                                   != info.output.heads.front().name )
      markInvalid( "output.tensor_names[0] '" + info.output.tensorNames.front()
                     + "' contradicts output.heads[0].name '" + info.output.heads.front().name
                     + "'" );
  }
  // Platform 10.0: offset (like scale) only executes under linear/mean_std —
  // declaring it with normalize "none" would silently do nothing.
  if ( info.preprocess.offset != 0.0 && info.preprocess.normalize != "linear"
       && info.preprocess.normalize != "mean_std" )
    markInvalid( "preprocess.offset only executes with normalize linear or mean_std "
                 "(declared knobs are never silently ignored)" );
  // #1044: preprocess.pad grows every fed window by 2·pad per side; an absurd
  // value would make the window (and the arithmetic behind it) unbounded.
  if ( info.preprocess.pad > kMaxPreprocessPad )
    markInvalid( "preprocess.pad " + std::to_string( info.preprocess.pad )
                 + " exceeds the resource bound " + std::to_string( kMaxPreprocessPad )
                 + " px (the fed window is tile_size + 2*halo + 2*pad per side)" );
  if ( !std::isnan( info.preprocess.clampMin ) && !std::isnan( info.preprocess.clampMax )
       && info.preprocess.clampMin >= info.preprocess.clampMax )
    markInvalid( "preprocess.clamp_min must be < preprocess.clamp_max" );
  if ( !coverageVal.isDouble() && !coverageVal.isNull() && !coverageVal.isUndefined() )
    markInvalid( "tiling.min_valid_coverage must be a number in [0, 1]" );
  if ( info.tiling.minValidCoverage < 0.0 || info.tiling.minValidCoverage > 1.0 )
    markInvalid( "tiling.min_valid_coverage must be in [0, 1]" );
  if ( !info.tiling.blend.empty() && info.tiling.blend != "none" && info.tiling.blend != "feather" )
    markInvalid( "tiling.blend '" + info.tiling.blend
                   + "' is unsupported (supported: none, feather)" );
  if ( !runtimeObj.contains( QStringLiteral( "provider" ) ) )
  {
    // no provider section: nothing to check
  }
  else if ( info.framework == "http" )
  {
    if ( info.runtime.provider.url.empty() )
      markInvalid( "framework 'http' requires runtime.provider.url" );
    else
    {
      // OCR-D-001: catalog-time private-host gate (same posture as runtime).
      // SICNU_HTTP_ALLOW_PRIVATE opts loopback fixtures back in.
      const char *raw = std::getenv( "SICNU_HTTP_ALLOW_PRIVATE" );
      bool allowPrivate = false;
      if ( raw != nullptr )
      {
        std::string value;
        for ( const char *c = raw; *c; ++c )
        {
          if ( *c == ' ' || *c == '\t' )
            continue;
          value += static_cast<char>( std::tolower( static_cast<unsigned char>( *c ) ) );
        }
        allowPrivate = value == "1" || value == "true" || value == "yes" || value == "on";
      }
      if ( !allowPrivate && sicnu::geo::offline::isPrivateHost( info.runtime.provider.url ) )
        markInvalid( "runtime.provider.url targets a private / loopback / link-local host "
                     "(set SICNU_HTTP_ALLOW_PRIVATE=1 to allow)" );
    }
  }
  else if ( info.framework == "python" )
  {
    if ( info.runtime.provider.workerScript.empty() )
      markInvalid( "framework 'python' requires runtime.provider.worker_script" );
  }
  else if ( !info.runtime.provider.url.empty() || !info.runtime.provider.workerScript.empty() )
  {
    markInvalid( "runtime.provider is declared for framework '" + info.framework
                   + "' which executes in-process - provider connections apply to the 'http' and "
                   "'python' frameworks only" );
  }

  // Provider fallback chain shape: 1..4 entries, no duplicates, never the
  // primary framework. A cycle-free chain is guaranteed by the no-duplicate
  // + no-primary rules (entries are only ever tried once, in order).
  if ( !info.runtime.frameworkFallback.empty() )
  {
    const std::vector<std::string> &chain = info.runtime.frameworkFallback;
    if ( chain.size() > 4 )
      markInvalid( "runtime.framework_fallback declares " + std::to_string( chain.size() )
                     + " entries; the maximum chain length is 4" );
    for ( const std::string &token : chain )
    {
      if ( token.empty() )
        markInvalid( "runtime.framework_fallback entries must be non-empty framework tokens" );
      else if ( token == info.framework )
        markInvalid( "runtime.framework_fallback must not repeat the primary framework '"
                       + info.framework + "'" );
    }
    for ( std::size_t i = 0; i < chain.size(); ++i )
      for ( std::size_t j = i + 1; j < chain.size(); ++j )
        if ( chain[i] == chain[j] )
          markInvalid( "runtime.framework_fallback declares '" + chain[i] + "' twice" );
  }

  // Ensemble contract: closed vocabulary, member count/weights, and the
  // structural exclusions (an ensemble is artifact-less; detection decode
  // and the ensemble surface are mutually exclusive).
  if ( obj.contains( QStringLiteral( "ensemble" ) ) )
  {
    const QJsonValue ensembleVal = obj.value( QStringLiteral( "ensemble" ) );
    if ( ensembleVal.isObject() )
    {
      info.ensemble.declared = true;
      const QJsonObject ensembleObj = ensembleVal.toObject();
      info.ensemble.combination = ensembleObj.value( QStringLiteral( "combination" ) ).toString().toStdString();
      info.ensemble.uncertainty = ensembleObj.value( QStringLiteral( "uncertainty" ) ).toString().toStdString();
      if ( const QJsonValue membersVal = ensembleObj.value( QStringLiteral( "members" ) ); membersVal.isArray() )
      {
        int memberIndex = 0;
        for ( const auto &entry : membersVal.toArray() )
        {
          if ( entry.isObject() )
          {
            ModelEnsembleMemberContract member;
            member.model = entry.toObject().value( QStringLiteral( "model" ) ).toString().toStdString();
            const QJsonValue weightVal = entry.toObject().value( QStringLiteral( "weight" ) );
            if ( weightVal.isDouble() )
              member.weight = weightVal.toDouble( 1.0 );
            else
              markInvalid( "ensemble.members[" + std::to_string( memberIndex )
                             + "].weight must be a number" );
            info.ensemble.members.push_back( std::move( member ) );
          }
          else if ( entry.isString() )
          {
            // Shorthand: "members": ["model-a", "model-b"] — equal weights.
            ModelEnsembleMemberContract member;
            member.model = entry.toString().toStdString();
            info.ensemble.members.push_back( std::move( member ) );
          }
          else
          {
            markInvalid( "ensemble.members[" + std::to_string( memberIndex )
                           + "] must be an object ({model, weight}) or a model id string" );
          }
          ++memberIndex;
        }
      }
      else if ( !membersVal.isUndefined() && !membersVal.isNull() )
      {
        markInvalid( "ensemble.members must be an array" );
      }
      // Platform 13.0: detection fusion contract (combination "wbf" only).
      const QJsonValue detectionVal = ensembleObj.value( QStringLiteral( "detection" ) );
      if ( !detectionVal.isUndefined() && !detectionVal.isObject() )
        markInvalid( "ensemble.detection must be an object" );
      if ( detectionVal.isObject() )
      {
        const QJsonObject detectionObj = detectionVal.toObject();
        if ( const QJsonValue iouVal = detectionObj.value( QStringLiteral( "iou_threshold" ) );
             iouVal.isDouble() )
          info.ensemble.detection.iouThreshold = iouVal.toDouble();
        else if ( !iouVal.isUndefined() )
          markInvalid( "ensemble.detection.iou_threshold must be a number" );
        if ( const QJsonValue skipVal =
               detectionObj.value( QStringLiteral( "skip_box_threshold" ) );
             skipVal.isDouble() )
          info.ensemble.detection.skipBoxThreshold = skipVal.toDouble();
        else if ( !skipVal.isUndefined() )
          markInvalid( "ensemble.detection.skip_box_threshold must be a number" );
      }
      // Platform 13.0: bounded member-execution budget (0 = auto). A
      // non-integral number is refused — silently truncating 3.7 to 3 would
      // change the admission budget the manifest asked for.
      const QJsonValue budgetVal = ensembleObj.value( QStringLiteral( "max_concurrent_members" ) );
      if ( budgetVal.isDouble() )
      {
        const double budgetNumber = budgetVal.toDouble();
        // static_cast<int> of a finite-but-huge whole number (or ±Inf, which
        // compares equal to its floor) is undefined. Refuse anything outside
        // the int domain before the cast; validate() still enforces 0..N.
        const double intMin = static_cast<double>( std::numeric_limits<int>::min() );
        const double intMax = static_cast<double>( std::numeric_limits<int>::max() );
        if ( !std::isfinite( budgetNumber ) || budgetNumber != std::floor( budgetNumber )
             || budgetNumber < intMin || budgetNumber > intMax )
          markInvalid( "ensemble.max_concurrent_members must be a whole number" );
        else
          info.ensemble.maxConcurrentMembers = static_cast<int>( budgetNumber );
      }
      else if ( !budgetVal.isUndefined() )
        markInvalid( "ensemble.max_concurrent_members must be a number" );
      // Platform 13.0: combine-stage compression ("none" | "deflate"); a
      // non-string value is a contract error, never a silent default.
      const QJsonValue stagingVal = ensembleObj.value( QStringLiteral( "staging_compression" ) );
      if ( stagingVal.isString() )
        info.ensemble.stagingCompression = stagingVal.toString().toStdString();
      else if ( !stagingVal.isUndefined() )
        markInvalid( "ensemble.staging_compression must be a string" );
      if ( const std::string issue = info.ensemble.validate(); !issue.empty() )
        markInvalid( issue );
      if ( info.ensemble.declared && !info.artifact.path.empty() )
        markInvalid( "an ensemble manifest declares no weights of its own - remove artifact.path "
                     "(members carry their own artifacts)" );
      // Platform 13.0: the ensemble manifest itself never declares a detection
      // decode contract — the fusion knobs live under `ensemble.detection` and
      // the decode contract belongs to the MEMBERS.
      if ( info.ensemble.declared && info.output.detectionDeclared )
        markInvalid( "ensemble execution combines member products - output.detection decode "
                       "belongs to the members (declaration knobs live under ensemble.detection "
                       "with combination 'wbf')" );
    }
    else
    {
      markInvalid( "ensemble must be an object" );
    }
  }

  // Platform 8.0: NCTHW is the explicit-time-axis layout and is legal only
  // on a sequence-collapse input; raster feeds stay NCHW.
  const bool sequenceInput = !info.inputs.empty()
                                 && info.inputs.front().temporalCollapse == "sequence";
  const std::string &inputLayout = info.input.layout;
  if ( !inputLayout.empty() && inputLayout != "NCHW" && inputLayout != "nchw" )
  {
    if ( ( inputLayout == "NCTHW" || inputLayout == "ncthw" ) && sequenceInput )
      ; // legal: sequence feeds carry the rank-5 time axis
    else
      markInvalid( "unsupported input layout '" + inputLayout
                     + "' (supported: NCHW, or NCTHW with temporal_collapse 'sequence')" );
  }
  if ( info.preprocess.normalize == "mean_std"
       && info.preprocess.mean.empty() && info.preprocess.stdv.empty() )
    markInvalid( "preprocess.normalize is mean_std but neither mean nor std is declared" );
  const size_t channelCount = info.supportedBandRoles.size();
  if ( channelCount > 0 )
  {
    if ( !info.preprocess.mean.empty() && info.preprocess.mean.size() != channelCount )
      markInvalid( "preprocess.mean has " + std::to_string( info.preprocess.mean.size() )
                   + " entries but the model declares " + std::to_string( channelCount ) + " band roles" );
    if ( !info.preprocess.stdv.empty() && info.preprocess.stdv.size() != channelCount )
      markInvalid( "preprocess.std has " + std::to_string( info.preprocess.stdv.size() )
                   + " entries but the model declares " + std::to_string( channelCount ) + " band roles" );
  }
  if ( info.preprocess.resize == "to_input" && ( info.input.width <= 0 || info.input.height <= 0 ) )
    markInvalid( "preprocess.resize is to_input but input.width/height are not declared" );

  // Declared-but-unenforced values must fail loudly instead of silently
  // running identity behaviour (#646) - the read-but-never-enforced class
  // that #632 closed for input.dtype.
  if ( !info.preprocess.normalize.empty()
       && info.preprocess.normalize != "none"
       && info.preprocess.normalize != "linear"
       && info.preprocess.normalize != "mean_std" )
    markInvalid( "unsupported preprocess.normalize '" + info.preprocess.normalize
                 + "' (supported: none, linear, mean_std)" );
  if ( !info.preprocess.nodataPolicy.empty() && info.preprocess.nodataPolicy != "zero" )
    markInvalid( "unsupported preprocess.nodata_policy '" + info.preprocess.nodataPolicy
                 + "' (only 'zero' is executed)" );
  // R20-02 (#646 class): interpolation/resize are closed vocabularies too —
  // every consumer treats them as binary (anything != "nearest" resamples
  // bilinear; anything != "to_input" never resizes), so a typo like
  // "bicubic"/"Nearest"/"to-input" silently degraded the resampling instead
  // of refusing the manifest.
  if ( !info.preprocess.interpolation.empty()
       && info.preprocess.interpolation != "bilinear"
       && info.preprocess.interpolation != "nearest" )
    markInvalid( "unsupported preprocess.interpolation '" + info.preprocess.interpolation
                 + "' (supported: bilinear, nearest)" );
  // "none" is the documented default spelling (model_catalog.h / manifest
  // docs) and equals an absent key — the per-input gate below accepts it
  // too, so the two sections stay one vocabulary.
  if ( !info.preprocess.resize.empty() && info.preprocess.resize != "none"
       && info.preprocess.resize != "to_input" )
    markInvalid( "unsupported preprocess.resize '" + info.preprocess.resize
                 + "' (supported: none, to_input)" );
  if ( info.tiling.tileSize > 0 )
  {
    if ( info.tiling.tileSize > 32768 )
      markInvalid( "tiling.tile_size " + std::to_string( info.tiling.tileSize )
                   + " is absurdly large (max 32768)" );
    if ( info.tiling.halo > info.tiling.tileSize / 2 )
      markInvalid( "tiling.halo " + std::to_string( info.tiling.halo )
                   + " exceeds tile_size/2 - the inference window would be memory-unbounded" );
    if ( info.tiling.overlap > info.tiling.tileSize / 2 )
      markInvalid( "tiling.overlap " + std::to_string( info.tiling.overlap )
                   + " exceeds tile_size/2" );
  }
  else if ( info.tiling.halo > 0 || info.tiling.overlap > 0 )
  {
    markInvalid( "tiling.halo/overlap declared but tiling.tile_size is not" );
  }
  // Platform 4.0 follow-up vocabulary is NOT implemented yet; declaring it
  // must fail loudly instead of being silently ignored (#646 discipline).
  // Platform 7.0: preprocess.pad / clamp_min / clamp_max are IMPLEMENTED by
  // the multimodal/temporal engine (runMultiInput) and refused at execution
  // time by engines that cannot honor them — the #646 loud-failure contract
  // now lives at the engine boundary where support actually differs.
  if ( info.preprocess.scale != 1.0
       && info.preprocess.normalize != "linear" && info.preprocess.normalize != "mean_std" )
    markInvalid( "preprocess.scale is declared but normalize is neither linear nor mean_std - "
                 "the scale would silently not execute; set normalize or remove the scale" );
  // Platform 4.0: detection decode contract. With `output.detection`
  // declared, the NMS and threshold vocabulary EXECUTES (decode → threshold
  // → whole-raster NMS/tile dedup → georeferenced vector), so those fields
  // are no longer declared-but-unenforced. Without it, the historical
  // rejections stand (declared-but-unimplemented = loud failure, #646).
  if ( info.output.detectionDeclared )
  {
    if ( const std::string detectionError = info.output.detection.validate(); !detectionError.empty() )
      markInvalid( detectionError );
    // R15-C C02: the decode contract's fixed-frame requirement is enforced at
    // REGISTRATION, not only at the engine boundary. A detection manifest that
    // can never run (no to_input resize, no fixed input extent, or multimodal
    // -only preprocess knobs) used to pass the catalog and fail the operator
    // after the artifact was loaded — the same checks
    // DetectionTileEngine::checkContract applies before the first forward.
    if ( info.preprocess.resize != "to_input" )
      markInvalid( "output.detection requires preprocess.resize 'to_input' (the head decodes "
                   "boxes in the fixed input frame; declared resize '"
                   + ( info.preprocess.resize.empty() ? std::string( "none" )
                                                      : info.preprocess.resize )
                   + "')" );
    if ( info.input.width <= 0 || info.input.height <= 0 )
      markInvalid( "output.detection requires a fixed input.width/height (the head decodes "
                   "boxes in the fixed input frame) - declare input.width and input.height" );
    if ( info.preprocess.pad > 0 || !std::isnan( info.preprocess.clampMin )
         || !std::isnan( info.preprocess.clampMax ) )
      markInvalid( "preprocess.pad / clamp_min / clamp_max are executed by the multi-input "
                   "engine; this detection model must drop them from the manifest" );
    // R15-C C02: the square-head ambiguity (R14-B A3). The engine feeds every
    // detection window at the declared input extent, so a dense per-pixel head
    // emits exactly width*height candidates; when the head's channel count C
    // equals that product the (1,C,N)/(1,N,C) axis is ambiguous and the C<=N
    // 'auto' heuristic has no answer (the runtime refuses it at decode time).
    // Registration now fails the manifest with an actionable token: declare
    // tensor_layout explicitly. Non-square heads keep the documented 'auto'
    // default bit-identically (yolo-ship-detection: C=6 vs 640*640).
    if ( info.output.detection.tensorLayout == "auto" && info.input.width > 0
         && info.input.height > 0 )
    {
      const int headChannels =
        ( info.output.detection.layout == "xywh_objectness" ? 5 : 4 )
        + static_cast<int>( info.output.detection.classes.size() );
      const long long fedPixels =
        static_cast<long long>( info.input.width ) * static_cast<long long>( info.input.height );
      if ( headChannels == fedPixels )
        markInvalid( "output.detection.tensor_layout 'auto' is ambiguous for this model: the "
                     "head carries "
                     + std::to_string( headChannels )
                     + " channels and the declared input frame "
                     + std::to_string( info.input.width ) + "x" + std::to_string( info.input.height )
                     + " feeds the same number of candidates for a dense head — declare "
                       "tensor_layout 'channels_first' or 'channels_last' explicitly" );
    }
    if ( info.postprocess.nms )
    {
      // The legacy spelling folds into the detection contract (its nms_iou
      // governs suppression); nothing is left unenforced.
      info.postprocess.nms = false;
    }
    if ( info.output.threshold >= 0.0 )
    {
      // Legacy `output.threshold` acts as the confidence gate when the
      // detection contract did not declare its own.
      if ( !detConfDeclared )
        info.output.detection.confThreshold = info.output.threshold;
      info.output.threshold = -1.0;
      // detection.validate() already ran above on the pre-fold value. The
      // legacy value is a detection threshold from this point onward, so the
      // folded result must satisfy the same closed range before it is adopted.
      if ( info.output.detection.confThreshold < 0.0 || info.output.detection.confThreshold > 1.0 )
        markInvalid( "output.detection.conf_threshold must be in [0, 1] (declared "
                     + std::to_string( info.output.detection.confThreshold ) + ")" );
    }
  }
  else
  {
    if ( info.postprocess.nms )
      markInvalid( "postprocess.nms is declared but not implemented by any runtime - remove it, or declare an output.detection contract" );
    if ( info.output.threshold >= 0.0 )
      markInvalid( "output.threshold is declared but not executed (use postprocess.mask_threshold, which the runtime enforces)" );
  }
  if ( info.postprocess.polygonize )
    markInvalid( "postprocess.polygonize is declared but not implemented by any runtime - remove it or implement mask->polygon chaining" );
  if ( info.postprocess.simplify > 0.0 )
    markInvalid( "postprocess.simplify is declared but not implemented by any runtime" );
  // Platform 10.0: EO domain contract vocabulary/range checks.
  if ( info.eo.declared )
  {
    if ( const std::string eoError = info.eo.validate(); !eoError.empty() )
      markInvalid( eoError );
  }
  // Platform 8.0 WP-E: the Labels class remap must be injective and
  // non-negative — a colliding remap would silently merge classes.
  {
    const std::vector<int> &mapping = info.postprocess.classMapping;
    for ( std::size_t i = 0; i < mapping.size(); ++i )
    {
      if ( mapping[i] < 0 )
        markInvalid( "postprocess.class_mapping values must be >= 0 (element "
                       + std::to_string( i ) + " is " + std::to_string( mapping[i] ) + ")" );
      // F-OPS-1: the Labels raster encoding stores product classes in Byte
      // (sentinel 255) or UInt16 (sentinel 65535, promoted when the product
      // domain needs it); a target at/above the sentinel would clamp into
      // NoData on write. 65534 is the hard representable ceiling.
      if ( mapping[i] > 65534 )
        markInvalid( "postprocess.class_mapping values must fit the UInt16 labels "
                     "encoding with 65535 reserved as NoData (element "
                       + std::to_string( i ) + " is " + std::to_string( mapping[i] ) + ")" );
      for ( std::size_t j = 0; j < i; ++j )
        if ( mapping[i] == mapping[j] )
          markInvalid( "postprocess.class_mapping maps classes "
                         + std::to_string( j ) + " and " + std::to_string( i ) + " to the same "
                         + "product class " + std::to_string( mapping[i] )
                         + " (a colliding remap silently merges classes)" );
      // F-OPS-1: the labels raster encodes product classes in UInt16 with
      // NoData=65535 — a remap target of 65535+ cannot be represented and
      // would clamp into the sentinel (or wrap), silently destroying the
      // class. The engine escalates Byte->UInt16 at 256 product classes;
      // nothing can save a target beyond the UInt16 domain.
      if ( mapping[i] > 65534 )
        markInvalid( "postprocess.class_mapping target " + std::to_string( mapping[i] )
                       + " (element " + std::to_string( i ) + ") exceeds the encodable "
                       + "labels domain (max 65534; 65535 is the NoData sentinel)" );
    }
  }
  // Platform 10.0: calibration temperature + morphology vocabulary/range.
  {
    const double t = info.postprocess.calibrationTemperature;
    if ( !std::isnan( t ) && t <= 0.0 )
      markInvalid( "postprocess.calibration_temperature must be > 0 (got "
                     + std::to_string( t ) + ")" );
    // Calibration only executes in the derived collapse (labels/mask/
    // confidence). Declaring it with the raw probability stack — or with a
    // head whose values are logits/distances, where pow() is meaningless or
    // NaN-producing — is a declared knob that would do nothing or corrupt.
    if ( !std::isnan( t ) )
    {
      if ( info.output.format.empty() || info.output.format == "probability" )
        markInvalid( "postprocess.calibration_temperature executes on labels/mask/confidence "
                     "products — declare an output.format or drop the calibration" );
      for ( const ModelHeadContract &head : info.output.heads )
        if ( head.confidence == "logit" || head.confidence == "distance" )
          markInvalid( "postprocess.calibration_temperature requires probability-valued head "
                       "semantics; head '" + head.name + "' declares '" + head.confidence + "'" );
    }
    if ( const std::string morphologyError = info.postprocess.validateMorphology();
         !morphologyError.empty() )
      markInvalid( morphologyError );
  }
  // Platform 4.0 raster-task output format vocabulary.
  if ( !info.output.format.empty() && info.output.format != "probability"
       && info.output.format != "labels" && info.output.format != "mask"
       && info.output.format != "confidence" )
    markInvalid( "unsupported output.format '" + info.output.format
                 + "' (supported: probability, labels, mask, confidence)" );

  // --- Manifest v3 contract validation (additive; v1/v2 unaffected) -----------
  if ( inputsMalformed )
    markInvalid( "'inputs' must be an array of input objects" );
  if ( inputsDeclaredAsArray && inputsVal.toArray().empty() )
    markInvalid( "'inputs' is declared but empty - declare at least one input object or remove the key" );
  if ( info.inputs.size() > 1 )
  {
    // Every declared input needs a unique non-empty name so the engine can
    // bind blobs unambiguously.
    for ( size_t i = 0; i < info.inputs.size(); ++i )
    {
      const ModelInputContract &in = info.inputs[i];
      if ( in.name.empty() )
        markInvalid( "multi-input manifests need a unique name per input (input "
                     + std::to_string( i ) + " has no name)" );
      for ( size_t j = 0; j < i; ++j )
      {
        if ( !in.name.empty() && in.name == info.inputs[j].name )
          markInvalid( "multi-input manifests need a unique name per input ('"
                       + in.name + "' is declared twice)" );
      }
    }
  }
  for ( const ModelInputContract &in : info.inputs )
  {
    if ( in.temporalLength < 0 )
      markInvalid( "input.temporal_length must be >= 0 (got " + std::to_string( in.temporalLength ) + ")" );
    // #1044: with missing_timestep=zero the DECLARED axis materializes in
    // memory frame by frame exactly like the provided axis — bound it with
    // the same ceiling the engine enforces for fed frame counts.
    if ( in.temporalLength > kMaxTemporalFrames )
      markInvalid( "input.temporal_length " + std::to_string( in.temporalLength )
                   + " exceeds the temporal lane bound of " + std::to_string( kMaxTemporalFrames )
                   + " (the declared time axis is materialized in memory; split the series "
                     "or coarsen it)" );
    // #1044: a fixed input extent sizes the resize target of
    // preprocess.resize=to_input per tile — inherit the tiling.tile_size
    // "absurdly large" bound so the resize cannot be driven to a
    // multi-terabyte allocation by a single manifest integer.
    if ( in.width > kMaxDeclaredInputPx || in.height > kMaxDeclaredInputPx )
      markInvalid( "input.width/height " + std::to_string( in.width ) + "x"
                     + std::to_string( in.height )
                     + " is absurdly large (max " + std::to_string( kMaxDeclaredInputPx )
                     + " per side) - the to_input resize target would be memory-unbounded" );
    if ( in.temporalCollapse != "channels" && in.temporalCollapse != "sequence" )
      markInvalid( "unsupported input.temporal_collapse '" + in.temporalCollapse
                   + "' (supported: 'channels', 'sequence')" );
    if ( in.temporalCollapse == "sequence" && in.temporalLength <= 0 && !in.temporalDynamic )
      markInvalid( "input.temporal_collapse 'sequence' requires either a fixed "
                   "temporal_length or dynamic T (declare \"temporal_dynamic\": true)" );
    if ( in.temporalCollapse == "sequence" && !in.layout.empty()
         && in.layout != "NCTHW" && in.layout != "ncthw" )
      markInvalid( "input.temporal_collapse 'sequence' feeds an explicit time axis "
                   "(rank-5 NCTHW) — input.layout must be NCTHW, got '" + in.layout + "'" );
  }
  if ( info.output.uncertainty != "none" && info.output.uncertainty != "entropy"
       && info.output.uncertainty != "margin" )
    markInvalid( "unsupported output.uncertainty '" + info.output.uncertainty
                 + "' (supported: none, entropy, margin)" );

  // --- Artifact path resolution (manifest-dir relative — never CWD) -----------
  if ( !info.artifact.path.empty() )
  {
    const QString written = QString::fromStdString( info.artifact.path );
    QFileInfo artifactInfo( written );
    if ( artifactInfo.isRelative() )
      artifactInfo = QFileInfo( QFileInfo( QString::fromStdString( source ) ).absoluteDir(), written );
    info.resolvedArtifactPath = artifactInfo.absoluteFilePath().toStdString();
  }

  return info;
}

} // namespace

// --- Platform 10.0: EO task vocabulary --------------------------------------

std::vector<std::string> eoTaskVocabulary()
{
  return { "segmentation", "detection", "classification", "change_detection",
           "regression", "instance_segmentation", "embedding", "super_resolution" };
}

std::string canonicalEoTask( const std::string &task )
{
  auto lower = []( std::string v )
  {
    std::transform( v.begin(), v.end(), v.begin(),
                    []( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
    return v;
  };
  const std::string t = lower( task );
  static const std::map<std::string, std::string> aliases = {
    { "semantic_segmentation", "segmentation" },
    { "object_detection", "detection" },
    { "scene_classification", "classification" },
    { "ssl", "embedding" },
    { "feature_embedding", "embedding" },
  };
  const auto vocab = eoTaskVocabulary();
  if ( std::find( vocab.begin(), vocab.end(), t ) != vocab.end() )
    return t;
  const auto it = aliases.find( t );
  return it != aliases.end() ? it->second : std::string();
}

std::string ModelInputContract::validate() const
{
  if ( !modality.empty() && modality != "optical" && modality != "sar" && modality != "dem"
       && modality != "mask" && modality != "aux" )
    return "modality '" + modality + "' is unsupported (supported: optical, sar, dem, mask, aux)";
  if ( !alignment.empty() && alignment != "none" && alignment != "reference" )
    return "alignment '" + alignment + "' is unsupported (supported: none, reference)";
  if ( !missingTimestep.empty() && missingTimestep != "refuse" && missingTimestep != "zero" )
    return "missing_timestep '" + missingTimestep
             + "' is unsupported (supported: refuse, zero)";
  if ( temporalLength > kMaxModelTemporalFrames )
    return "temporal_length " + std::to_string( temporalLength ) + " exceeds the temporal bound "
             + std::to_string( kMaxModelTemporalFrames )
             + " frames (split the series or coarsen it)";
  // The vocabulary check above has already reduced the legal states to
  // empty/refuse/zero; keep only the substantive applicability gate.
  if ( temporalLength <= 0 && !missingTimestep.empty() && !temporalDynamic )
    return "missing_timestep is declared but temporal_length is 0 - the policy would never apply";
  if ( temporalCollapse != "channels" && temporalCollapse != "sequence" )
    return "temporal_collapse '" + temporalCollapse
             + "' is unsupported (supported: channels, sequence)";
  if ( temporalCollapse == "sequence" )
  {
    if ( temporalLength <= 0 && !temporalDynamic )
      return "temporal_collapse 'sequence' requires a fixed temporal_length > 0 or "
               "temporal_dynamic: true (the feed then defines T)";
    if ( layout != "NCTHW" && layout != "ncthw" )
      return "temporal_collapse 'sequence' feeds an explicit time axis (rank-5 NCTHW) "
               "- declare input.layout \"NCTHW\", got '" + layout + "'";
  }
  if ( temporalDynamic && temporalCollapse != "sequence" )
    return "temporal_dynamic requires temporal_collapse 'sequence' (the channel fold has "
             "a manifest-fixed T by definition)";
  // Platform 9.0 per-input preprocess override: same closed vocabulary and
  // sanity rules as the global section — an override that would be refused
  // as a global contract must not become legal by hiding inside an input.
  if ( preprocessDeclared )
  {
    if ( !preprocess.normalize.empty() && preprocess.normalize != "none"
         && preprocess.normalize != "linear" && preprocess.normalize != "mean_std" )
      return "inputs[].preprocess.normalize '" + preprocess.normalize
               + "' is unsupported (supported: none, linear, mean_std)";
    if ( preprocess.normalize == "mean_std" && preprocess.mean.empty() && preprocess.stdv.empty() )
      return "inputs[].preprocess.normalize is mean_std but neither mean nor std is declared";
    if ( preprocess.resize == "to_input" && width <= 0 && height <= 0 )
      return "inputs[].preprocess.resize 'to_input' requires a fixed input width/height";
    if ( preprocess.pad > 0 )
      return "inputs[].preprocess.pad is not executed per feed (tile padding is "
               "grid-global) — declare it in the global preprocess section";
    if ( !preprocess.resize.empty() && preprocess.resize != "none" )
      return "inputs[].preprocess.resize '" + preprocess.resize
               + "' is not executed per feed — declare it in the global preprocess section";
    // R20-02 (R2-3, mirrors the resize/pad posture directly above): the
    // multi-input stitch resamples with the GLOBAL preprocess
    // interpolation only — a per-feed interpolation is never executed per
    // feed, so a non-empty value here is the same declared-but-inert class
    // the resize/pad refusals close. Point it at the global section.
    if ( !preprocess.interpolation.empty() )
      return "inputs[].preprocess.interpolation '" + preprocess.interpolation
               + "' is not executed per feed — declare it in the global preprocess section";
  }
  return {};
}

std::string ModelPostprocessContract::validateMorphology() const
{
  if ( morphology.empty() )
  {
    if ( morphologyKernelPx != 3 )
      return "postprocess.morphology_kernel_px is declared but postprocess.morphology is off — "
             "a declared knob is never silently ignored";
    return {};
  }
  if ( morphology != "erode" && morphology != "dilate" && morphology != "open"
       && morphology != "close" )
    return "postprocess.morphology '" + morphology
           + "' is not part of the vocabulary (erode, dilate, open, close)";
  if ( morphologyKernelPx < 3 || morphologyKernelPx % 2 == 0 || morphologyKernelPx > 65 )
    return "postprocess.morphology_kernel_px must be an odd value in [3, 65] (got "
             + std::to_string( morphologyKernelPx ) + ") — the streaming window memory scales "
             "with the kernel edge";
  return {};
}

std::string ModelEoDomainContract::validate() const
{
  // Manifest-facing calibration vocabulary. Production spellings mirror the
  // platform-wide SICNU_RADIOMETRIC_STATE vocabulary (radiometric_state.h,
  // #1450) plus the manifest-only "any" wildcard: the SAR backscatter
  // calibration states (sigma0/beta0, alongside gamma0) must be accepted
  // here or models trained on calibrated SAR inputs are rejected at
  // registration before the runtime preflight can compare states (#1472
  // review). Manifest aliases (dn, boa_reflectance, sar_pair_metric,
  // sar_texture) stay intentionally outside — manifests declare the
  // production spelling.
  static const char *kStates[] = { "radiance", "toa_reflectance", "surface_reflectance",
                                   "brightness_temperature", "digital_number", "gamma0",
                                   "sigma0", "beta0",
                                   "indices", "any" };
  if ( !calibrationState.empty() )
  {
    bool known = false;
    for ( const char *state : kStates )
      if ( calibrationState == state )
        known = true;
    if ( !known )
      return "eo.calibration.state '" + calibrationState
             + "' is not part of the radiometric-state vocabulary (radiance, toa_reflectance, "
               "surface_reflectance, brightness_temperature, digital_number, gamma0, sigma0, "
               "beta0, indices, any)";
    if ( calibrationEnforced && calibrationState == "any" )
      return "eo.calibration.state 'any' cannot be enforced (an enforced calibration must name "
             "a concrete state)";
  }
  else if ( calibrationEnforced )
  {
    return "eo.calibration.enforced requires eo.calibration.state";
  }
  if ( !crsFamily.empty() && crsFamily != "any" && crsFamily != "geographic"
       && crsFamily != "projected" )
    return "eo.grid.crs_family '" + crsFamily
           + "' is not part of the vocabulary (any, geographic, projected)";
  for ( const auto &entry : wavelengthsNm )
  {
    const ModelWavelengthWindowNm &w = entry.second;
    if ( w.minNm <= 0.0 || w.maxNm <= 0.0 )
      return "eo.wavelengths_nm['" + entry.first
             + "'] must carry positive bounds (both min and max, nanometers)";
    if ( w.minNm > w.maxNm )
      return "eo.wavelengths_nm['" + entry.first + "'] min (" + std::to_string( w.minNm )
             + ") exceeds max (" + std::to_string( w.maxNm ) + ")";
  }
  return {};
}

std::string ModelHeadContract::validate() const
{
  if ( role != "segmentation" && role != "classification" && role != "detection"
       && role != "embedding" && role != "uncertainty" && role != "auxiliary" )
    return "role '" + role
             + "' is unsupported (supported: segmentation, classification, detection, embedding, "
               "uncertainty, auxiliary)";
  if ( !layout.empty() && layout != "NCHW" && layout != "NCTHW" )
    return "layout '" + layout + "' is unsupported (supported: NCHW, NCTHW)";
  if ( confidence != "probability" && confidence != "logit" && confidence != "distance" )
    return "confidence '" + confidence + "' is unsupported (supported: probability, logit, distance)";
  return {};
}

std::string ModelDetectionContract::validate() const
{
  if ( layout != "xywh_objectness" && layout != "xywh_class_scores" )
    return "output.detection.layout '" + layout
             + "' is unsupported (supported: xywh_objectness, xywh_class_scores)";
  if ( tensorLayout != "auto" && tensorLayout != "channels_first" && tensorLayout != "channels_last" )
    return "output.detection.tensor_layout '" + tensorLayout
             + "' is unsupported (supported: auto, channels_first, channels_last)";
  if ( confThreshold < 0.0 || confThreshold > 1.0 )
    return "output.detection.conf_threshold must be in [0, 1] (declared "
             + std::to_string( confThreshold ) + ")";
  if ( nmsIou <= 0.0 || nmsIou > 1.0 )
    return "output.detection.nms_iou must be in (0, 1] (declared "
             + std::to_string( nmsIou ) + ")";
  if ( maxDetections < 1 )
    return "output.detection.max_detections must be >= 1 (declared "
             + std::to_string( maxDetections ) + ")";
  if ( classes.empty() )
    return "output.detection.classes must declare at least one class name";
  return {};
}

// Ensemble member count ceiling: an ensemble materializes every member's
// staged probability stack, so the member axis is a bounded allocation axis,
// not an unbounded one (#1044 failure class).
inline constexpr int kMaxEnsembleMembers = 16;

// Platform 13.0: the auto member-execution budget (manifest
// `ensemble.max_concurrent_members` absent). 4 bounds the concurrent engine
// buffers (window + batch per running member) while giving real parallelism
// for the typical 2-8 member ensemble; the budget bounds CONCURRENCY only —
// the VRAM ledger remains the device-memory admission authority.
inline constexpr int kAutoMemberConcurrency = 4;

std::string ModelEnsembleDetectionContract::validate() const
{
  if ( !std::isfinite( iouThreshold ) || iouThreshold <= 0.0 || iouThreshold > 1.0 )
    return "ensemble.detection.iou_threshold must be a finite value in (0, 1]";
  if ( !std::isfinite( skipBoxThreshold ) || skipBoxThreshold < 0.0
       || skipBoxThreshold >= 1.0 )
    return "ensemble.detection.skip_box_threshold must be a finite value in [0, 1)";
  return {};
}

bool ModelEnsembleDetectionContract::isDefault() const
{
  return iouThreshold == 0.55 && skipBoxThreshold == 0.0;
}

std::string ModelEnsembleContract::validate() const
{
  if ( members.size() < 2 )
    return "ensemble.members must declare at least 2 members";
  if ( static_cast<int>( members.size() ) > kMaxEnsembleMembers )
    return "ensemble.members declares " + std::to_string( members.size() )
             + " members; the maximum is " + std::to_string( kMaxEnsembleMembers );
  for ( std::size_t i = 0; i < members.size(); ++i )
  {
    if ( members[i].model.empty() )
      return "ensemble.members[" + std::to_string( i ) + "] declares no model reference";
    if ( !std::isfinite( members[i].weight ) || members[i].weight < 0.0
         || members[i].weight > 1.0e9 )
      return "ensemble.members[" + std::to_string( i ) + "] weight must be a finite value in [0, 1e9]";
  }
  // Duplicate member references would double-count one model's vote/weight —
  // a silent semantics change. Reference them twice with two weights? That is
  // what the weight field is FOR; a duplicate entry is always an authoring bug.
  for ( std::size_t i = 0; i < members.size(); ++i )
    for ( std::size_t j = i + 1; j < members.size(); ++j )
      if ( members[i].model == members[j].model )
        return "ensemble.members references model '" + members[i].model + "' twice";
  const std::string combo = effectiveCombination();
  if ( combo != "weighted_mean" && combo != "weighted_vote" && combo != "wbf" )
    return "ensemble.combination '" + combination
             + "' is unsupported (supported: weighted_mean, weighted_vote, mean, wbf)";
  const std::string unc = uncertainty.empty() ? "auto" : uncertainty;
  if ( unc != "auto" && unc != "none" && unc != "variance" && unc != "agreement" )
    return "ensemble.uncertainty '" + uncertainty
             + "' is unsupported (supported: auto, none, variance, agreement)";
  if ( unc == "variance" && combo == "weighted_vote" )
    return "ensemble.uncertainty 'variance' contradicts combination 'weighted_vote' "
             "(per-class variance is undefined over hard-label votes; use 'agreement')";
  if ( unc == "agreement" && combo == "weighted_mean" )
    return "ensemble.uncertainty 'agreement' contradicts combination 'weighted_mean' "
             "(vote share is undefined without a vote; use 'variance')";
  // Platform 13.0: "wbf" fuses detection boxes; the box set carries no
  // per-pixel uncertainty band (auto/none are legal and publish none).
  if ( combo == "wbf" && ( unc == "variance" || unc == "agreement" ) )
    return "ensemble.uncertainty '" + unc + "' contradicts combination 'wbf' "
             "(a fused box set carries no per-pixel uncertainty; use 'auto' or 'none')";
  if ( const std::string detectionIssue = detection.validate(); !detectionIssue.empty() )
    return detectionIssue;
  if ( !detection.isDefault() && combo != "wbf" )
    return "ensemble.detection declares fusion knobs but the combination is '" + combo
             + "' - the detection fusion contract applies to combination 'wbf' only";
  if ( maxConcurrentMembers < 0 || maxConcurrentMembers > kMaxEnsembleMembers )
    return "ensemble.max_concurrent_members must be 0 (auto) or 1.."
           + std::to_string( kMaxEnsembleMembers );
  if ( !stagingCompression.empty() && stagingCompression != "none"
       && stagingCompression != "deflate" )
    return "ensemble.staging_compression '" + stagingCompression
             + "' is unsupported (supported: none, deflate)";
  return {};
}

int ModelEnsembleContract::effectiveMaxConcurrentMembers() const
{
  if ( maxConcurrentMembers > 0 )
    return maxConcurrentMembers;
  const int memberCount = static_cast<int>( members.size() );
  return std::max( 1, std::min( memberCount, kAutoMemberConcurrency ) );
}

bool ModelEnsembleContract::stagingCompressed() const
{
  return stagingCompression != "none";
}

std::string ModelEnsembleContract::effectiveCombination() const
{
  if ( combination.empty() || combination == "mean" )
    return "weighted_mean";
  return combination;
}

std::string ModelInfo::identityTag() const
{
  const std::string idPart = stableId();
  const std::string &versionPart = modelVersion.empty() ? std::string( "0" ) : modelVersion;
  return idPart + "@" + versionPart;
}

Json::Value ModelInfo::toJson() const
{
  Json::Value out( Json::objectValue );
  out["name"] = name;
  // Platform 4.0 identity surface (additive).
  out["id"] = stableId();
  out["model_version"] = modelVersion.empty() ? "0" : modelVersion;
  if ( !license.empty() )
    out["license"] = license;
  if ( !source.empty() )
    out["source"] = source;
  if ( manifestVersion > 0 )
    out["manifest_version"] = manifestVersion;
  if ( !contentDigest.empty() )
    out["content_digest"] = contentDigest;
  // Platform 9.0 (M7): package identity projection (additive).
  if ( auxFilesDeclared )
  {
    Json::Value package( Json::objectValue );
    Json::Value auxFilesJson( Json::arrayValue );
    for ( const ModelAuxFileContract &aux : auxFiles )
    {
      Json::Value auxJson( Json::objectValue );
      auxJson["path"] = aux.path;
      auxJson["role"] = aux.role;
      if ( !aux.checksum.empty() )
        auxJson["checksum"] = aux.checksum;
      if ( aux.sizeBytes > 0 )
        auxJson["size_bytes"] = static_cast<Json::UInt64>( aux.sizeBytes );
      auxFilesJson.append( auxJson );
    }
    if ( !auxFilesJson.empty() )
      package["aux_files"] = auxFilesJson;
    if ( !packageDigest.empty() )
      package["digest"] = packageDigest;
    if ( !package.empty() )
      out["package"] = package;
  }
  out["task"] = task;
  if ( const std::string canonical = canonicalEoTask( task ); !canonical.empty() )
    out["task_canonical"] = canonical;
  if ( eo.declared )
  {
    Json::Value eoOut( Json::objectValue );
    if ( !eo.wavelengthsNm.empty() )
    {
      Json::Value waves( Json::objectValue );
      for ( const auto &entry : eo.wavelengthsNm )
      {
        Json::Value window( Json::arrayValue );
        window.append( entry.second.minNm );
        window.append( entry.second.maxNm );
        waves[entry.first.c_str()] = window;
      }
      eoOut["wavelengths_nm"] = waves;
    }
    if ( !eo.calibrationState.empty() )
    {
      Json::Value calib( Json::objectValue );
      calib["state"] = eo.calibrationState;
      if ( eo.calibrationEnforced )
        calib["enforced"] = true;
      eoOut["calibration"] = calib;
    }
    if ( !eo.crsFamily.empty() )
    {
      Json::Value grid( Json::objectValue );
      grid["crs_family"] = eo.crsFamily;
      eoOut["grid"] = grid;
    }
    out["eo"] = eoOut;
  }
  out["input"] = inputType;
  out["output"] = outputType;
  out["framework"] = framework;
  if ( !path.empty() )
    out["path"] = path;
  out["gpu"] = gpu;
  if ( accuracy >= 0.0 )
    out["accuracy"] = accuracy;
  if ( !description.empty() )
    out["description"] = description;
  if ( !tags.empty() )
    appendJsonArray( out, "tags", tags );
  if ( !sensors.empty() )
    appendJsonArray( out, "sensors", sensors );
  if ( !supportedBandRoles.empty() )
    appendJsonArray( out, "band_roles", supportedBandRoles );
  if ( !modalities.empty() )
    appendJsonArray( out, "modalities", modalities );
  if ( !polarizations.empty() )
    appendJsonArray( out, "polarizations", polarizations );
  if ( temporalLength > 0 )
    out["temporal_length"] = temporalLength;
  if ( !radiometricState.empty() )
    out["radiometric_state"] = radiometricState;
  if ( minResolutionMeters >= 0.0 || maxResolutionMeters >= 0.0 )
  {
    Json::Value resRange( Json::arrayValue );
    resRange.append( minResolutionMeters );
    resRange.append( maxResolutionMeters );
    out["resolution_range"] = resRange;
  }
  Json::Value runtimeJson( Json::objectValue );
  runtimeJson["gpu"] = runtime.gpu;
  runtimeJson["estimated_vram_mb"] = runtime.estimatedVramMb;
  runtimeJson["supports_tiling"] = supportsTiling;
  runtimeJson["cpu_fallback"] = runtime.cpuFallback;
  runtimeJson["estimated_ram_mb"] = runtime.estimatedRamMb;
  if ( !runtime.device.empty() )
    runtimeJson["device"] = runtime.device;
  // Platform 7.0 external provider connection.
  if ( !runtime.provider.url.empty() || !runtime.provider.workerScript.empty() )
  {
    Json::Value p( Json::objectValue );
    if ( !runtime.provider.url.empty() )
      p["url"] = runtime.provider.url;
    if ( !runtime.provider.workerScript.empty() )
      p["worker_script"] = runtime.provider.workerScript;
    if ( !runtime.provider.interpreter.empty() )
      p["interpreter"] = runtime.provider.interpreter;
    if ( runtime.provider.timeoutMs != 30000 )
      p["timeout_ms"] = runtime.provider.timeoutMs;
    if ( runtime.provider.maxBodyMb != 256 )
      p["max_body_mb"] = static_cast<Json::Int64>( runtime.provider.maxBodyMb );
    runtimeJson["provider"] = p;
  }
  if ( !runtime.frameworkFallback.empty() )
    appendJsonArray( runtimeJson, "framework_fallback", runtime.frameworkFallback );
  out["runtime"] = runtimeJson;
  // Ensemble contract projection (additive; re-registering an inspected
  // manifest must keep working, so members round-trip as objects).
  if ( ensemble.declared )
  {
    Json::Value ensembleJson( Json::objectValue );
    Json::Value membersJson( Json::arrayValue );
    for ( const ModelEnsembleMemberContract &member : ensemble.members )
    {
      Json::Value m( Json::objectValue );
      m["model"] = member.model;
      m["weight"] = member.weight;
      membersJson.append( m );
    }
    ensembleJson["members"] = membersJson;
    if ( !ensemble.combination.empty() )
      ensembleJson["combination"] = ensemble.combination;
    if ( !ensemble.uncertainty.empty() )
      ensembleJson["uncertainty"] = ensemble.uncertainty;
    out["ensemble"] = ensembleJson;
  }

  // Manifest v2 surface (additive; PART B consumers ignore unknown keys).
  out["readiness"] = modelReadinessName( readiness );
  if ( !readinessReason.empty() )
    out["readiness_reason"] = readinessReason;
  if ( !resolvedArtifactPath.empty() )
    out["resolved_artifact_path"] = resolvedArtifactPath;
  if ( !artifact.path.empty() || !artifact.checksum.empty() || artifact.sizeBytes > 0 )
  {
    Json::Value artifactJson( Json::objectValue );
    if ( !artifact.path.empty() )
      artifactJson["path"] = artifact.path;
    if ( !artifact.checksum.empty() )
      artifactJson["checksum"] = artifact.checksum;
    if ( artifact.sizeBytes > 0 )
      artifactJson["size_bytes"] = Json::Value::UInt64( artifact.sizeBytes );
    out["artifact"] = artifactJson;
  }
  if ( input.width > 0 || input.height > 0 || !input.dtype.empty()
       || !input.bandRoles.empty() || !input.layout.empty() )
  {
    Json::Value inputJson( Json::objectValue );
    if ( !input.dataType.empty() )
      inputJson["data_type"] = input.dataType;
    if ( !input.dtype.empty() )
      inputJson["dtype"] = input.dtype;
    if ( !input.layout.empty() )
      inputJson["layout"] = input.layout;
    if ( !input.bandRoles.empty() )
      appendJsonArray( inputJson, "band_roles", input.bandRoles );
    if ( input.width > 0 )
      inputJson["width"] = input.width;
    if ( input.height > 0 )
      inputJson["height"] = input.height;
    out["input_contract"] = inputJson;
  }
  // Manifest v3 surface: every declared input, in order (the flat
  // "input_contract" above stays the inputs[0] mirror for v2 consumers).
  if ( !inputs.empty() )
  {
    Json::Value inputsJson( Json::arrayValue );
    for ( const ModelInputContract &in : inputs )
    {
      Json::Value inJson( Json::objectValue );
      if ( !in.name.empty() )
        inJson["name"] = in.name;
      if ( !in.dataType.empty() )
        inJson["data_type"] = in.dataType;
      if ( !in.dtype.empty() )
        inJson["dtype"] = in.dtype;
      if ( !in.layout.empty() )
        inJson["layout"] = in.layout;
      if ( !in.bandRoles.empty() )
        appendJsonArray( inJson, "band_roles", in.bandRoles );
      if ( in.width > 0 )
        inJson["width"] = in.width;
      if ( in.height > 0 )
        inJson["height"] = in.height;
      if ( in.temporalLength > 0 )
        inJson["temporal_length"] = in.temporalLength;
      if ( !in.temporalCollapse.empty() && in.temporalCollapse != "channels" )
        inJson["temporal_collapse"] = in.temporalCollapse;
      if ( in.temporalDynamic )
        inJson["temporal_dynamic"] = true;
      if ( !in.modality.empty() )
        inJson["modality"] = in.modality;
      if ( !in.alignment.empty() )
        inJson["alignment"] = in.alignment;
      if ( !in.missingTimestep.empty() )
        inJson["missing_timestep"] = in.missingTimestep;
      inputsJson.append( inJson );
    }
    out["inputs"] = inputsJson;
  }
  if ( !preprocess.normalize.empty() || !preprocess.mean.empty() || !preprocess.stdv.empty()
       || preprocess.scale != 1.0 || !preprocess.resize.empty()
       || !std::isnan( preprocess.clampMin ) || !std::isnan( preprocess.clampMax )
       || preprocess.pad > 0 )
  {
    Json::Value pre( Json::objectValue );
    if ( !preprocess.normalize.empty() )
      pre["normalize"] = preprocess.normalize;
    if ( !preprocess.mean.empty() )
    {
      Json::Value arr( Json::arrayValue );
      for ( double v : preprocess.mean )
        arr.append( v );
      pre["mean"] = arr;
    }
    if ( !preprocess.stdv.empty() )
    {
      Json::Value arr( Json::arrayValue );
      for ( double v : preprocess.stdv )
        arr.append( v );
      pre["std"] = arr;
    }
    if ( preprocess.scale != 1.0 )
      pre["scale"] = preprocess.scale;
    if ( !preprocess.resize.empty() )
      pre["resize"] = preprocess.resize;
    if ( !preprocess.interpolation.empty() )
      pre["interpolation"] = preprocess.interpolation;
    if ( !preprocess.nodataPolicy.empty() )
      pre["nodata_policy"] = preprocess.nodataPolicy;
    // Platform 7.0 additions.
    if ( !std::isnan( preprocess.clampMin ) )
      pre["clamp_min"] = preprocess.clampMin;
    if ( !std::isnan( preprocess.clampMax ) )
      pre["clamp_max"] = preprocess.clampMax;
    if ( preprocess.pad > 0 )
      pre["pad"] = preprocess.pad;
    if ( preprocess.offset != 0.0 )
      pre["offset"] = preprocess.offset; // Platform 10.0
    out["preprocess"] = pre;
  }
  if ( tiling.tileSize > 0 || tiling.overlap > 0 || tiling.halo > 0 || tiling.batchSize != 1
       || tiling.minValidCoverage > 0.0 )
  {
    Json::Value t( Json::objectValue );
    t["supported"] = tiling.supported;
    if ( tiling.tileSize > 0 )
      t["tile_size"] = tiling.tileSize;
    if ( tiling.overlap > 0 )
      t["overlap"] = tiling.overlap;
    if ( tiling.halo > 0 )
      t["halo"] = tiling.halo;
    if ( tiling.batchSize != 1 )
      t["batch_size"] = tiling.batchSize;
    if ( tiling.minValidCoverage > 0.0 )
      t["min_valid_coverage"] = tiling.minValidCoverage;
    out["tiling"] = t;
  }
  if ( !output.tensorNames.empty() || !output.classes.empty() || output.threshold >= 0.0
       || output.uncertainty != "none" || !output.format.empty() || output.detectionDeclared
       || output.headsDeclared )
  {
    Json::Value o( Json::objectValue );
    if ( !output.type.empty() )
      o["type"] = output.type;
    if ( !output.tensorNames.empty() )
      appendJsonArray( o, "tensor_names", output.tensorNames );
    if ( !output.classes.empty() )
      appendJsonArray( o, "classes", output.classes );
    if ( output.threshold >= 0.0 )
      o["threshold"] = output.threshold;
    if ( !output.uncertainty.empty() && output.uncertainty != "none" )
      o["uncertainty"] = output.uncertainty;
    if ( !output.format.empty() )
      o["format"] = output.format;
    if ( output.detectionDeclared )
    {
      Json::Value d( Json::objectValue );
      d["layout"] = output.detection.layout;
      d["tensor_layout"] = output.detection.tensorLayout;
      d["conf_threshold"] = output.detection.confThreshold;
      d["nms_iou"] = output.detection.nmsIou;
      d["max_detections"] = output.detection.maxDetections;
      appendJsonArray( d, "classes", output.detection.classes );
      o["detection"] = d;
    }
    // Platform 7.0 typed heads surface.
    if ( output.headsDeclared )
    {
      Json::Value headsJson( Json::arrayValue );
      for ( const ModelHeadContract &head : output.heads )
      {
        Json::Value h( Json::objectValue );
        h["name"] = head.name;
        h["role"] = head.role;
        if ( !head.layout.empty() )
          h["layout"] = head.layout;
        if ( !head.dtype.empty() )
          h["dtype"] = head.dtype;
        if ( !head.classes.empty() )
          appendJsonArray( h, "classes", head.classes );
        h["confidence"] = head.confidence;
        headsJson.append( h );
      }
      o["heads"] = headsJson;
    }
    out["output_contract"] = o;
  }
  if ( postprocess.nms || postprocess.maskThreshold >= 0.0 || postprocess.polygonize
       || postprocess.simplify > 0.0 || !postprocess.classMapping.empty()
       || !std::isnan( postprocess.calibrationTemperature ) || !postprocess.morphology.empty() )
  {
    Json::Value p( Json::objectValue );
    if ( postprocess.nms )
      p["nms"] = true;
    if ( postprocess.maskThreshold >= 0.0 )
      p["mask_threshold"] = postprocess.maskThreshold;
    if ( postprocess.polygonize )
      p["polygonize"] = true;
    if ( postprocess.simplify > 0.0 )
      p["simplify"] = postprocess.simplify;
    if ( !postprocess.classMapping.empty() )
    {
      Json::Value mapping( Json::arrayValue );
      for ( int mapped : postprocess.classMapping )
        mapping.append( mapped );
      p["class_mapping"] = mapping;
    }
    if ( !std::isnan( postprocess.calibrationTemperature ) )
      p["calibration_temperature"] = postprocess.calibrationTemperature; // Platform 10.0
    if ( !postprocess.morphology.empty() )
    {
      p["morphology"] = postprocess.morphology; // Platform 10.0
      p["morphology_kernel_px"] = postprocess.morphologyKernelPx;
    }
    out["postprocess"] = p;
  }

  out["sourceManifest"] = sourceManifest;
  return out;
}

Json::Value ModelCandidate::toJson() const
{
  Json::Value out( Json::objectValue );
  out["model"] = model.toJson();
  out["score"] = score;
  out["compatible"] = compatible;
  Json::Value matches( Json::arrayValue );
  for ( const auto &r : matchReasons )
    matches.append( r );
  out["match_reasons"] = matches;
  Json::Value incompat( Json::arrayValue );
  for ( const auto &r : incompatibilityReasons )
    incompat.append( r );
  out["incompatibility_reasons"] = incompat;
  return out;
}

/// Checksum cache entry: an artifact verified during an earlier load.
struct ModelCatalog::VerifiedArtifact
{
  QString path;
  unsigned long long sizeBytes = 0;
  qint64 mtimeMs = 0;
  std::string checksumHex;
};

ModelCatalog &ModelCatalog::instance()
{
  static ModelCatalog catalog;
  return catalog;
}

std::string ModelCatalog::defaultModelsDirectory()
{
  const QString envDir = QProcessEnvironment::systemEnvironment().value(
    QStringLiteral( "SICNU_MODELS_DIR" ) );
  if ( !envDir.isEmpty() )
    return envDir.toStdString();

  // Review P1-6: the process working directory is NOT a model search root.
  // Manifests select the worker process a model runs in, so a "models/"
  // folder in an untrusted launch directory (shared drive, course pack,
  // student folder) must never outrank — or silently replace — the bundled
  // catalog. Use SICNU_MODELS_DIR to point at a project-local catalog.
  if ( QCoreApplication::instance() )
  {
    const QDir appModels( QCoreApplication::applicationDirPath()
                          + QStringLiteral( "/../models" ) );
    if ( appModels.exists() )
      return appModels.absolutePath().toStdString();
  }

#ifdef SICNU_SOURCE_DIR
  {
      const QDir sourceModels(
          QDir( QString::fromUtf8( SICNU_SOURCE_DIR ) ).filePath( QStringLiteral( "models" ) ) );
      if ( sourceModels.exists() )
        return sourceModels.absolutePath().toStdString();
  }
#endif

  // Nothing exists yet: name the bundled location (never the CWD, and never
  // an empty string — QDir("") would scan the working directory).
  if ( QCoreApplication::instance() )
    return QDir( QCoreApplication::applicationDirPath() + QStringLiteral( "/../models" ) )
      .absolutePath().toStdString();
  return QDir::home().filePath( QStringLiteral( ".exp-rs/models" ) ).toStdString();
}

void ModelCatalog::setDirectory( const std::string &dir )
{
  {
    std::lock_guard<std::mutex> lock( catalogMutex() );
    mDirectory = dir;
    mLoaded = false;
  }
  reload();
}

std::string ModelCatalog::directory() const
{
  std::lock_guard<std::mutex> lock( catalogMutex() );
  return mDirectory.empty() ? defaultModelsDirectory() : mDirectory;
}

bool ModelCatalog::verifyArtifactLocked( ModelInfo &info ) const
{
  auto fail = [&info]( ModelReadiness state, std::string reason ) {
    info.readiness = state;
    // P1-8: the artifact/digest family reports through the SAME path-prefixed
    // shape as parseManifest's markInvalid — one error contract surface.
    if ( !info.sourceManifest.empty() )
      reason = info.sourceManifest + ": " + reason;
    info.readinessReason = std::move( reason );
    return false;
  };
  if ( info.artifact.path.empty() )
    return fail( ModelReadiness::MissingArtifact,
                 "manifest declares no artifact path (template manifest — download weights and set artifact.path)" );
  const QString resolved = QString::fromStdString( info.resolvedArtifactPath );
  QFileInfo artifactInfo( resolved );
  if ( !artifactInfo.exists() || !artifactInfo.isFile() )
    return fail( ModelReadiness::MissingArtifact, "artifact not found: " + info.resolvedArtifactPath );
  if ( info.artifact.sizeBytes > 0
       && static_cast<unsigned long long>( artifactInfo.size() ) != info.artifact.sizeBytes )
    return fail( ModelReadiness::ChecksumMismatch,
                 "artifact size mismatch: manifest declares " + std::to_string( info.artifact.sizeBytes )
                   + " bytes, file has "
                   + std::to_string( static_cast<unsigned long long>( artifactInfo.size() ) ) );

  // Platform 4.0 identity: ALWAYS hash the artifact bytes (declared checksum
  // or not). The digest is the session-identity anchor — same path with
  // different bytes must never share a runtime session. Bounded
  // (path, size, mtime) memo so unchanged weights are hashed once.
  const qint64 mtimeMs = artifactInfo.lastModified().toMSecsSinceEpoch();
  const unsigned long long sizeBytes = static_cast<unsigned long long>( artifactInfo.size() );
  std::string actual;
  for ( const auto &verified : mVerified )
  {
    if ( verified.path == resolved && verified.sizeBytes == sizeBytes && verified.mtimeMs == mtimeMs )
    {
      actual = verified.checksumHex;
      break;
    }
  }
  if ( actual.empty() )
  {
    actual = artifactSha256Hex( resolved.toStdString() );
    if ( actual.empty() )
      return fail( ModelReadiness::ChecksumMismatch,
                   "artifact unreadable while computing content digest: " + info.resolvedArtifactPath );
    if ( mVerified.size() > 64 )
      mVerified.clear(); // bounded cache; re-hashing is only a cost, never a correctness issue
    mVerified.push_back( VerifiedArtifact{ resolved, sizeBytes, mtimeMs, actual } );
  }
  info.contentDigest = actual;

  // Platform 9.0 (M7): auxiliary package files are digest-bound like the
  // weights — an ontology or preprocess config that silently changed would
  // invalidate reproducibility. Verified at resolve time regardless of
  // whether the WEIGHTS declare a checksum; a mismatched or missing aux file
  // fails readiness (the package never half-loads).
  if ( info.auxFilesDeclared && !info.auxFiles.empty() )
  {
    const QDir manifestDir =
      QFileInfo( QString::fromStdString( info.sourceManifest ) ).absoluteDir();
    std::string composite = actual; // the weights digest anchors the package digest
    for ( const ModelAuxFileContract &aux : info.auxFiles )
    {
      QString auxPath = QString::fromStdString( aux.path );
      if ( !auxPath.isEmpty() && QDir::isRelativePath( auxPath ) )
        auxPath = manifestDir.filePath( auxPath );
      const QFileInfo auxInfo( auxPath );
      if ( !auxInfo.exists() || !auxInfo.isFile() )
        return fail( ModelReadiness::MissingArtifact,
                     "auxiliary file ('" + aux.role + "') not found: " + aux.path );
      if ( aux.sizeBytes > 0
           && static_cast<unsigned long long>( auxInfo.size() ) != aux.sizeBytes )
        return fail( ModelReadiness::ChecksumMismatch,
                     "auxiliary file '" + aux.path + "' size mismatch: manifest declares "
                       + std::to_string( aux.sizeBytes ) + " bytes, file has "
                       + std::to_string( static_cast<unsigned long long>( auxInfo.size() ) ) );
      const std::string auxDigest = artifactSha256Hex( auxPath.toStdString() );
      if ( auxDigest.empty() )
        return fail( ModelReadiness::ChecksumMismatch,
                     "auxiliary file '" + aux.path + "' is unreadable while computing its digest" );
      if ( !aux.checksum.empty() )
      {
        const QString auxExpected = normalizedChecksum( aux.checksum );
        if ( QString::fromStdString( auxDigest ) != auxExpected )
          return fail( ModelReadiness::ChecksumMismatch,
                       "auxiliary file '" + aux.path + "' checksum mismatch: expected "
                         + auxExpected.toStdString() + ", computed " + auxDigest );
      }
      composite += "|" + aux.role + ":" + auxDigest;
    }
    info.packageDigest = QString::fromUtf8(
                           QCryptographicHash::hash(
                             QByteArray::fromStdString( composite ), QCryptographicHash::Sha256 )
                           .toHex() )
                           .toStdString();
  }

  if ( info.artifact.checksum.empty() )
    return true; // digest recorded for identity; no declared digest to enforce

  const QString expected = normalizedChecksum( info.artifact.checksum );
  if ( expected.size() != 64 )
    return fail( ModelReadiness::InvalidManifest,
                 "artifact checksum is not a valid SHA-256 hex digest" );
  if ( QString::fromStdString( actual ) != expected )
    return fail( ModelReadiness::ChecksumMismatch,
                 "artifact checksum mismatch: expected " + expected.toStdString()
                   + ", computed " + actual );
  return true;
}

void ModelCatalog::ensureLoadedLocked() const
{
  if ( mLoaded )
    return;

  mModels.clear();
  mIssues.clear();
  const QDir dir( QString::fromStdString( mDirectory.empty() ? defaultModelsDirectory() : mDirectory ) );
  if ( dir.exists() )
  {
    std::vector<std::string> seenNames;
    std::vector<std::string> seenIds;
    const auto entries = dir.entryInfoList( QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name );
    for ( const auto &entry : entries )
    {
      const QString manifestPath = QDir( entry.absoluteFilePath() ).filePath( QStringLiteral( "model.json" ) );
      QFile file( manifestPath );
      if ( !file.open( QIODevice::ReadOnly ) )
      {
        mIssues.push_back( { manifestPath.toStdString(), "manifest not readable" } );
        continue;
      }

      QJsonParseError parseError{};
      const QJsonDocument doc = QJsonDocument::fromJson( file.readAll(), &parseError );
      if ( parseError.error != QJsonParseError::NoError || !doc.isObject() )
      {
        mIssues.push_back( { manifestPath.toStdString(),
                             "manifest is not valid JSON: "
                               + parseError.errorString().toStdString() } );
        continue;
      }

      ModelInfo info = parseManifest( doc.object(), manifestPath.toStdString() );
      if ( info.name.empty() )
      {
        mIssues.push_back( { manifestPath.toStdString(), "manifest has no 'name'" } );
        continue;
      }
      if ( std::find( seenNames.begin(), seenNames.end(), info.name ) != seenNames.end() )
      {
        mIssues.push_back( { manifestPath.toStdString(),
                             "duplicate model name '" + info.name + "' (first manifest wins)" } );
        continue;
      }
      seenNames.push_back( info.name );
      // Platform 4.0 identity: an explicit `id` is also a uniqueness contract.
      const std::string stable = info.stableId();
      if ( std::find( seenIds.begin(), seenIds.end(), stable ) != seenIds.end() )
      {
        mIssues.push_back( { manifestPath.toStdString(),
                             "duplicate model id '" + stable + "' (first manifest wins)" } );
        continue;
      }
      seenIds.push_back( stable );

      // Catalog-static readiness: contract errors parsed above already set
      // InvalidManifest; otherwise verify the artifact itself (which sets
      // MissingArtifact / ChecksumMismatch / InvalidManifest on failure).
      // Ensemble manifests carry no weights of their own — their member
      // references are validated after the full scan (validateEnsembleMembers).
      if ( info.readiness == ModelReadiness::InvalidManifest )
      {
        // reason kept from parseManifest
      }
      else if ( info.ensemble.declared )
      {
        info.readiness = ModelReadiness::Ready;
        info.readinessReason.clear();
      }
      else if ( verifyArtifactLocked( info ) )
      {
        info.readiness = ModelReadiness::Ready;
        info.readinessReason.clear();
      }
      mModels.push_back( std::move( info ) );
    }
  }
  validateEnsembleMembersLocked();
  mLoaded = true;
}

/// Post-scan ensemble member validation. Runs once per load with every
/// scanned entry in hand: each member reference must resolve to exactly one
/// OTHER catalog entry, and that entry must not itself be an ensemble (no
/// nesting — a nested ensemble would multiply the member axis silently).
/// Caller holds the catalog mutex.
void ModelCatalog::validateEnsembleMembersLocked() const
{
  for ( ModelInfo &ensemble : mModels )
  {
    if ( !ensemble.ensemble.declared || ensemble.readiness == ModelReadiness::InvalidManifest )
      continue;
    for ( const ModelEnsembleMemberContract &member : ensemble.ensemble.members )
    {
      const std::string &ref = member.model;
      std::size_t matches = 0;
      bool memberIsEnsemble = false;
      ModelReadiness memberReadiness = ModelReadiness::Ready;
      std::string memberReadinessReason;
      for ( const ModelInfo &candidate : mModels )
      {
        if ( candidate.stableId() == ref || candidate.identityTag() == ref || candidate.name == ref )
        {
          ++matches;
          memberIsEnsemble = candidate.ensemble.declared;
          memberReadiness = candidate.readiness;
          memberReadinessReason = candidate.readinessReason;
        }
      }
      if ( matches == 1 && ( ref == ensemble.stableId() || ref == ensemble.identityTag()
                             || ref == ensemble.name ) )
      {
        ensemble.readiness = ModelReadiness::InvalidManifest;
        ensemble.readinessReason = "ensemble.members references the ensemble itself ('" + ref + "')";
        break;
      }
      if ( matches == 0 )
      {
        ensemble.readiness = ModelReadiness::InvalidManifest;
        ensemble.readinessReason = "ensemble.members reference '" + ref
                                     + "' resolves to no catalog model";
        break;
      }
      if ( matches > 1 )
      {
        ensemble.readiness = ModelReadiness::InvalidManifest;
        ensemble.readinessReason = "ensemble.members reference '" + ref
                                     + "' is ambiguous (" + std::to_string( matches )
                                     + " catalog matches)";
        break;
      }
      if ( memberIsEnsemble )
      {
        ensemble.readiness = ModelReadiness::InvalidManifest;
        ensemble.readinessReason = "ensemble.members reference '" + ref
                                     + "' is itself an ensemble - nesting is not supported";
        break;
      }
      if ( memberReadiness != ModelReadiness::Ready )
      {
        // A broken member (missing weights, checksum mismatch) must not be
        // listed as a runnable ensemble — the ensemble inherits the verdict.
        ensemble.readiness = ModelReadiness::InvalidManifest;
        ensemble.readinessReason = "ensemble.members reference '" + ref + "' is not ready: "
                                     + memberReadinessReason;
        break;
      }
    }
  }
}

void ModelCatalog::reload()
{
  std::lock_guard<std::mutex> lock( catalogMutex() );
  mLoaded = false;
  ensureLoadedLocked();
}

std::vector<ModelInfo> ModelCatalog::models() const
{
  std::lock_guard<std::mutex> lock( catalogMutex() );
  ensureLoadedLocked();
  std::vector<ModelInfo> combined = mModels;
  // A registered entry shadows scanned manifests with the same stable id.
  combined.erase( std::remove_if( combined.begin(), combined.end(),
                                  [ this ]( const ModelInfo &model ) {
                                    return std::any_of(
                                      mRegistered.begin(), mRegistered.end(),
                                      [ & ]( const ModelInfo &registered ) {
                                        return registered.stableId() == model.stableId()
                                        || registered.name == model.name;
                                      } );
                                  } ),
                  combined.end() );
  combined.insert( combined.end(), mRegistered.begin(), mRegistered.end() );
  // unregister() hides entries (scanned ones reappear on reload).
  combined.erase( std::remove_if( combined.begin(), combined.end(),
                                  [ this ]( const ModelInfo &model ) {
                                    return std::find( mUnregistered.begin(), mUnregistered.end(),
                                                      model.stableId() ) != mUnregistered.end()
                                           || std::find( mUnregistered.begin(), mUnregistered.end(),
                                                         model.name ) != mUnregistered.end();
                                  } ),
                  combined.end() );
  return combined;
}

std::vector<ModelInfo> ModelCatalog::modelsByTask( const std::string &task ) const
{
  std::lock_guard<std::mutex> lock( catalogMutex() );
  ensureLoadedLocked();
  // F-S-operators-framework-02-05 (#2159): compare CANONICAL EO tasks — the
  // execution layer normalizes through canonicalEoTask (inference_plan.cpp),
  // so a raw string compare hid aliases / differently-cased manifest tasks.
  const std::string canonicalTask = canonicalEoTask( task );
  const auto matchesTask = [ & ]( const ModelInfo &model ) {
    if ( model.task == task )
      return true;
    const std::string modelTask = canonicalEoTask( model.task );
    return !canonicalTask.empty() && !modelTask.empty() && modelTask == canonicalTask;
  };
  std::vector<ModelInfo> result;
  for ( const auto &model : mModels )
  {
    const bool shadowed = std::any_of(
      mRegistered.begin(), mRegistered.end(), [ & ]( const ModelInfo &registered ) {
        return registered.stableId() == model.stableId()
          || registered.name == model.name;
      } );
    if ( !shadowed && matchesTask( model ) )
      result.push_back( model );
  }
  for ( const auto &model : mRegistered )
  {
    if ( matchesTask( model ) )
      result.push_back( model );
  }
  // unregister() hides entries (scanned ones reappear on reload).
  result.erase( std::remove_if( result.begin(), result.end(),
                                [ this ]( const ModelInfo &model ) {
                                  return std::find( mUnregistered.begin(), mUnregistered.end(),
                                                    model.stableId() ) != mUnregistered.end()
                                         || std::find( mUnregistered.begin(), mUnregistered.end(),
                                                       model.name ) != mUnregistered.end();
                                } ),
                result.end() );
  return result;
}

std::optional<ModelInfo> ModelCatalog::find( const std::string &name ) const
{
  std::lock_guard<std::mutex> lock( catalogMutex() );
  return findLocked( name );
}

std::optional<ModelInfo> ModelCatalog::findLocked( const std::string &idOrName ) const
{
  ensureLoadedLocked();
  auto isUnregistered = [ & ]( const ModelInfo &model ) {
    const std::string &stable = model.stableId();
    return std::find( mUnregistered.begin(), mUnregistered.end(), model.name ) != mUnregistered.end()
           || std::find( mUnregistered.begin(), mUnregistered.end(), stable ) != mUnregistered.end();
  };
  // 1) programmatic entries shadow scanned manifests;
  // 2) stable id beats name;
  // 3) name is the historical fallback.
  for ( const auto &model : mRegistered )
  {
    if ( !isUnregistered( model ) && !model.id.empty() && model.id == idOrName )
      return model;
  }
  for ( const auto &model : mModels )
  {
    if ( !isUnregistered( model ) && !model.id.empty() && model.id == idOrName )
      return model;
  }
  for ( const auto &model : mRegistered )
  {
    if ( !isUnregistered( model ) && model.name == idOrName )
      return model;
  }
  for ( const auto &model : mModels )
  {
    if ( !isUnregistered( model ) && model.name == idOrName )
      return model;
  }
  return std::nullopt;
}

std::vector<ModelCatalogIssue> ModelCatalog::issues() const
{
  std::lock_guard<std::mutex> lock( catalogMutex() );
  ensureLoadedLocked();
  return mIssues;
}

std::vector<ModelCandidate> ModelCatalog::rankModels( const ModelQueryCriteria &criteria ) const
{
  std::lock_guard<std::mutex> lock( catalogMutex() );
  ensureLoadedLocked();
  std::vector<ModelInfo> combined = mModels;
  combined.erase( std::remove_if( combined.begin(), combined.end(),
                                  [ this ]( const ModelInfo &model ) {
                                    const bool shadowed = std::any_of(
                                      mRegistered.begin(), mRegistered.end(),
                                      [ & ]( const ModelInfo &registered ) {
                                        return registered.stableId() == model.stableId()
                                        || registered.name == model.name;
                                      } );
                                    const bool removed =
                                      std::find( mUnregistered.begin(), mUnregistered.end(),
                                                 model.stableId() ) != mUnregistered.end()
                                      || std::find( mUnregistered.begin(), mUnregistered.end(),
                                                    model.name ) != mUnregistered.end();
                                    return shadowed || removed;
                                  } ),
                  combined.end() );
  combined.insert( combined.end(), mRegistered.begin(), mRegistered.end() );
  combined.erase( std::remove_if( combined.begin(), combined.end(),
                                  [ this ]( const ModelInfo &model ) {
                                    return std::find( mUnregistered.begin(), mUnregistered.end(),
                                                      model.stableId() ) != mUnregistered.end()
                                           || std::find( mUnregistered.begin(), mUnregistered.end(),
                                                         model.name ) != mUnregistered.end();
                                  } ),
                  combined.end() );

  std::vector<ModelCandidate> candidates;
  candidates.reserve( combined.size() );

  for ( const auto &model : combined )
  {
    ModelCandidate cand;
    cand.model = model;
    cand.score = 0.5; // base baseline score
    cand.compatible = true;

    // 0. Availability is a hard gate: a model whose artifact is missing or
    // whose manifest is broken cannot be selected however well it scores.
    if ( model.readiness != ModelReadiness::Ready )
    {
      cand.compatible = false;
      cand.score -= 0.4;
      cand.incompatibilityReasons.push_back(
        std::string( "Model not ready (" ) + modelReadinessName( model.readiness ) + "): "
        + ( model.readinessReason.empty() ? std::string( "no explanation recorded" )
                                          : model.readinessReason ) );
    }

    // 1. Task compatibility (hard requirement if requested). Canonical
    // comparison, like modelsByTask and the execution layer
    // (F-S-operators-framework-02-05, #2159).
    if ( !criteria.task.empty() )
    {
      const std::string modelCanonical = canonicalEoTask( model.task );
      const std::string wantedCanonical = canonicalEoTask( criteria.task );
      const bool taskMatch =
        model.task == criteria.task
        || ( !wantedCanonical.empty() && !modelCanonical.empty()
             && modelCanonical == wantedCanonical );
      if ( taskMatch )
      {
        cand.score += 0.3;
        cand.matchReasons.push_back( "Exact task match: " + criteria.task );
      }
      else
      {
        cand.compatible = false;
        cand.score -= 0.4;
        cand.incompatibilityReasons.push_back( "Task mismatch (expected: " + criteria.task + ", model: " + model.task + ")" );
      }
    }

    // 2. Sensor domain compatibility
    if ( !criteria.sensor.empty() )
    {
      if ( model.sensors.empty() )
      {
        cand.score += 0.05;
        cand.matchReasons.push_back( "Sensor-agnostic model" );
      }
      else
      {
        bool sensorMatch = false;
        for ( const auto &s : model.sensors )
        {
          if ( s == criteria.sensor )
          {
            sensorMatch = true;
            break;
          }
        }
        if ( sensorMatch )
        {
          cand.score += 0.15;
          cand.matchReasons.push_back( "Trained on sensor: " + criteria.sensor );
        }
        else
        {
          cand.score -= 0.1;
          cand.incompatibilityReasons.push_back( "Sensor not listed in model training domain" );
        }
      }
    }

    // 3. Band-role compatibility (hard gate when both sides declare roles)
    if ( !criteria.bandRoles.empty() )
    {
      if ( model.supportedBandRoles.empty() )
      {
        cand.score += 0.02;
        cand.matchReasons.push_back( "Model band roles unspecified (assumed compatible)" );
      }
      else
      {
        size_t covered = 0;
        for ( const auto &role : criteria.bandRoles )
        {
          if ( std::find( model.supportedBandRoles.begin(), model.supportedBandRoles.end(), role )
               != model.supportedBandRoles.end() )
            ++covered;
        }
        if ( covered == 0 )
        {
          cand.compatible = false;
          cand.score -= 0.3;
          cand.incompatibilityReasons.push_back(
            "None of the requested band roles are supported by the model (requested "
            + std::to_string( criteria.bandRoles.size() ) + " roles, model expects "
            + std::to_string( model.supportedBandRoles.size() ) + ")" );
        }
        else if ( covered < criteria.bandRoles.size() )
        {
          cand.compatible = false;
          cand.score -= 0.15;
          cand.incompatibilityReasons.push_back(
            "Band roles partially covered: " + std::to_string( covered ) + "/"
            + std::to_string( criteria.bandRoles.size() )
            + " requested roles supported by the model" );
        }
        else
        {
          cand.score += 0.15;
          cand.matchReasons.push_back( "Band roles cover the requested bands" );
        }
      }
    }

    // 4. Resolution range check
    if ( criteria.resolutionMeters > 0.0 )
    {
      if ( model.minResolutionMeters > 0.0 && criteria.resolutionMeters < model.minResolutionMeters * 0.5 )
      {
        cand.score -= 0.1;
        cand.incompatibilityReasons.push_back( "Spatial resolution finer than model minimum recommended" );
      }
      else if ( model.maxResolutionMeters > 0.0 && criteria.resolutionMeters > model.maxResolutionMeters * 2.0 )
      {
        cand.score -= 0.1;
        cand.incompatibilityReasons.push_back( "Spatial resolution coarser than model maximum recommended" );
      }
      else if ( model.minResolutionMeters > 0.0 || model.maxResolutionMeters > 0.0 )
      {
        cand.score += 0.1;
        cand.matchReasons.push_back( "Spatial resolution fits model design range" );
      }
    }

    // 5. Hardware and GPU availability
    if ( model.gpu )
    {
      if ( criteria.gpuAvailable )
      {
        cand.score += 0.1;
        cand.matchReasons.push_back( "GPU accelerated runtime available" );
        if ( criteria.maxVramMb > 0 && model.estimatedVramMb > criteria.maxVramMb )
        {
          if ( model.cpuFallback )
          {
            cand.score -= 0.05;
            cand.incompatibilityReasons.push_back( "VRAM budget exceeded; fallback to CPU execution" );
          }
          else
          {
            cand.compatible = false;
            cand.incompatibilityReasons.push_back( "Required VRAM exceeds available budget and CPU fallback is disabled" );
          }
        }
      }
      else
      {
        if ( model.cpuFallback )
        {
          cand.score -= 0.05;
          cand.matchReasons.push_back( "CPU fallback enabled (GPU not available)" );
        }
        else
        {
          cand.compatible = false;
          cand.incompatibilityReasons.push_back( "GPU required but not available on host" );
        }
      }
    }
    else
    {
      cand.matchReasons.push_back( "CPU lightweight runtime" );
    }

    // 6. Benchmark accuracy factor
    if ( model.accuracy >= 0.0 )
    {
      cand.score += model.accuracy * 0.1;
      cand.matchReasons.push_back( "Reported benchmark accuracy: " + std::to_string( model.accuracy ) );
    }

    cand.score = std::clamp( cand.score, 0.0, 1.0 );
    candidates.push_back( std::move( cand ) );
  }

  // Sort candidates: compatible models first, then descending by composite score
  std::sort( candidates.begin(), candidates.end(), []( const ModelCandidate &a, const ModelCandidate &b ) {
    if ( a.compatible != b.compatible )
      return a.compatible > b.compatible;
    if ( a.score != b.score )
      return a.score > b.score;
    // Deterministic tertiary key (#646): equal scores must not depend on
    // unordered_map iteration order (std::sort is not stable).
    return a.model.name < b.model.name;
  } );

  return candidates;
}

std::optional<std::string> ModelCatalog::resolveArtifactPath( const std::string &modelReference,
                                                              std::string *error )
{
  if ( modelReference.empty() )
  {
    if ( error )
      *error = "empty model reference";
    return std::nullopt;
  }
  const QFileInfo direct( QString::fromStdString( modelReference ) );
  if ( direct.exists() && direct.isFile() )
    return direct.absoluteFilePath().toStdString();

  const auto model = ModelCatalog::instance().find( modelReference );
  if ( !model )
  {
    if ( error )
      *error = "model reference is neither an existing file nor a catalog name: " + modelReference;
    return std::nullopt;
  }
  if ( model->readiness != ModelReadiness::Ready )
  {
    if ( error )
      *error = "model '" + model->name + "' is not ready ("
               + modelReadinessName( model->readiness ) + "): "
               + ( model->readinessReason.empty() ? std::string( "unavailable" )
                                                  : model->readinessReason );
    return std::nullopt;
  }
  // Ensemble entries carry no weights of their own — there is no artifact
  // path to resolve. Execution must go by reference through the model
  // execution service (resolveModelReference + the ensemble engine).
  if ( model->ensemble.declared )
  {
    if ( error )
      *error = "model '" + model->name
                 + "' is an ensemble and resolves no weight file; execute it by reference "
                   "through the inference operators (rs:infer / task adapters)";
    return std::nullopt;
  }
  return model->resolvedArtifactPath;
}


// --- Platform 4.0: authoritative registry surface ----------------------------

bool ModelCatalog::registerManifestJson( const std::string &json, const std::string &source,
                                         std::string *error )
{
  QJsonParseError parseError{};
  const QJsonDocument doc = QJsonDocument::fromJson( QByteArray::fromStdString( json ), &parseError );
  if ( parseError.error != QJsonParseError::NoError || !doc.isObject() )
  {
    if ( error )
      *error = "manifest is not valid JSON: " + parseError.errorString().toStdString();
    return false;
  }
  ModelInfo info = parseManifest( doc.object(), source );
  if ( info.name.empty() )
  {
    if ( error )
      *error = "manifest has no 'name'";
    return false;
  }
  if ( info.readiness == ModelReadiness::InvalidManifest )
  {
    if ( error )
      *error = "manifest contract invalid: " + info.readinessReason;
    return false;
  }
  std::lock_guard<std::mutex> lock( catalogMutex() );
  // Cold-process registration must validate ensemble member references against
  // the complete registry, not an empty never-scanned mModels list. Every
  // other query entry establishes this invariant through ensureLoadedLocked.
  ensureLoadedLocked();
  // Artifact verification (sets Ready / MissingArtifact / ChecksumMismatch).
  // A not-ready entry still registers — the registry mirrors reality; runs
  // refuse non-ready models at execution time. Ensemble entries carry no
  // weights of their own: readiness is Ready only when every member
  // reference resolves against the full registry (scanned + registered),
  // mirroring the post-scan validation of the file-discovery path.
  if ( info.ensemble.declared )
  {
    info.readiness = ModelReadiness::Ready;
    info.readinessReason.clear();
    for ( const ModelEnsembleMemberContract &member : info.ensemble.members )
    {
      const std::string &ref = member.model;
      const char *why = nullptr;
      // Self-reference first: a fresh registration is not yet in the lists,
      // so the direct comparison is the only reliable check.
      if ( ref == info.stableId() || ref == info.identityTag() || ref == info.name )
        why = "ensemble.members references the ensemble itself";
      std::size_t matches = 0;
      bool memberIsEnsemble = false;
      ModelReadiness memberReadiness = ModelReadiness::Ready;
      std::string memberReadinessReason;
      if ( !why )
      {
        const auto consider = [ & ]( const ModelInfo &candidate ) {
          if ( candidate.stableId() == ref || candidate.identityTag() == ref || candidate.name == ref )
          {
            ++matches;
            memberIsEnsemble = candidate.ensemble.declared;
            memberReadiness = candidate.readiness;
            memberReadinessReason = candidate.readinessReason;
          }
        };
        for ( const ModelInfo &candidate : mRegistered )
          consider( candidate );
        for ( const ModelInfo &candidate : mModels )
          consider( candidate );
        if ( matches == 0 )
          why = "ensemble.members reference resolves to no catalog model";
        else if ( matches > 1 )
          why = "ensemble.members reference is ambiguous";
        else if ( memberIsEnsemble )
          why = "ensemble.members reference is itself an ensemble - nesting is not supported";
        else if ( memberReadiness != ModelReadiness::Ready )
          why = "ensemble.members reference is not ready";
      }
      if ( why )
      {
        info.readiness = ModelReadiness::InvalidManifest;
        info.readinessReason = std::string( why ) + " ('" + ref + "')"
                                 + ( memberReadinessReason.empty()
                                       ? std::string()
                                       : ": " + memberReadinessReason );
        break;
      }
    }
  }
  else
  {
    verifyArtifactLocked( info );
  }
  if ( info.readiness == ModelReadiness::Ready )
    info.readinessReason.clear();
  const std::string stable = info.stableId();
  mUnregistered.erase( std::remove_if( mUnregistered.begin(), mUnregistered.end(),
                                       [ & ]( const std::string &gone ) {
                                         return gone == stable || gone == info.name;
                                       } ),
                       mUnregistered.end() );
  mRegistered.erase( std::remove_if( mRegistered.begin(), mRegistered.end(),
                                     [ & ]( const ModelInfo &existing ) {
                                       return existing.stableId() == stable
                                              || existing.name == info.name;
                                     } ),
                     mRegistered.end() );
  mRegistered.push_back( std::move( info ) );
  return true;
}

bool ModelCatalog::unregister( const std::string &idOrName )
{
  std::lock_guard<std::mutex> lock( catalogMutex() );
  // Registered overlay entries are removed outright; scanned entries are
  // shadowed until the next reload().
  const std::size_t before = mRegistered.size();
  mRegistered.erase( std::remove_if( mRegistered.begin(), mRegistered.end(),
                                     [ & ]( const ModelInfo &existing ) {
                                       return existing.stableId() == idOrName
                                              || existing.name == idOrName;
                                     } ),
                     mRegistered.end() );
  if ( mRegistered.size() != before )
  {
    // The overlay may have shadowed a scanned manifest by stable id OR name.
    // Letting that scanned entry reappear immediately would make unregister()
    // a no-op for the registry identity the caller removed; shadow it until
    // the next reload just like a directly removed scanned entry.
    if ( const auto shadowed = findLocked( idOrName ) )
    {
      const std::string stable = shadowed->stableId();
      if ( std::find( mUnregistered.begin(), mUnregistered.end(), stable ) == mUnregistered.end() )
        mUnregistered.push_back( stable );
      if ( std::find( mUnregistered.begin(), mUnregistered.end(), shadowed->name ) == mUnregistered.end() )
        mUnregistered.push_back( shadowed->name );
    }
    return true;
  }
  if ( findLocked( idOrName ) )
  {
    if ( std::find( mUnregistered.begin(), mUnregistered.end(), idOrName ) == mUnregistered.end() )
      mUnregistered.push_back( idOrName );
    return true;
  }
  return false;
}

namespace {

/// Catalog-level health report without re-locking (caller holds the mutex).
Json::Value healthReportLocked( const ModelInfo &model )
{
  Json::Value out( Json::objectValue );
  out["id"] = model.stableId();
  out["identity_tag"] = model.identityTag();
  out["readiness"] = modelReadinessName( model.readiness );
  out["ok"] = model.readiness == ModelReadiness::Ready;
  if ( !model.readinessReason.empty() )
    out["readiness_reason"] = model.readinessReason;
  out["artifact_present"] =
    !model.resolvedArtifactPath.empty()
    && QFileInfo( QString::fromStdString( model.resolvedArtifactPath ) ).isFile();
  out["content_digest"] = model.contentDigest;
  out["framework"] = model.framework;
  out["runtime_device"] = model.runtime.device.empty() ? "auto" : model.runtime.device;
  out["source_manifest"] = model.sourceManifest;
  return out;
}

} // namespace

Json::Value ModelCatalog::inspect( const std::string &idOrName ) const
{
  std::lock_guard<std::mutex> lock( catalogMutex() );
  const auto model = findLocked( idOrName );
  if ( !model )
    return Json::Value( Json::nullValue );
  Json::Value out = model->toJson();
  out["identity_tag"] = model->identityTag();
  out["stable_id"] = model->stableId();
  out["health"] = healthReportLocked( *model );
  return out;
}

std::vector<std::string> ModelCatalog::validateManifestJson( const std::string &json ) const
{
  return validateManifestJson( json, std::string() );
}

std::vector<std::string> ModelCatalog::validateManifestJson( const std::string &json,
                                                             const std::string &manifestPath ) const
{
  std::vector<std::string> issues;
  const auto prefix = [&manifestPath]( std::string message ) {
    if ( !manifestPath.empty() )
      message = manifestPath + ": " + message;
    return message;
  };
  QJsonParseError parseError{};
  const QJsonDocument doc = QJsonDocument::fromJson( QByteArray::fromStdString( json ), &parseError );
  if ( parseError.error != QJsonParseError::NoError || !doc.isObject() )
  {
    issues.push_back( prefix( "manifest is not valid JSON: " + parseError.errorString().toStdString() ) );
    return issues;
  }
  // The manifest path flows into parseManifest so every markInvalid finding
  // carries the path prefix (P1-8 quadruple: path + field + expected/actual).
  ModelInfo info = parseManifest( doc.object(), manifestPath );
  if ( info.name.empty() )
    issues.push_back( prefix( "manifest has no 'name'" ) );
  if ( info.readiness == ModelReadiness::InvalidManifest && !info.readinessReason.empty() )
    issues.push_back( info.readinessReason );
  return issues;
}

std::optional<ModelInfo> ModelCatalog::resolve( const std::string &idVersionRef,
                                                std::string *error ) const
{
  std::lock_guard<std::mutex> lock( catalogMutex() );
  // swarm-review OPS-RT-5: resolve() was the ONLY query entry that skipped
  // ensureLoadedLocked(), so on a cold process (nothing had listed/found a
  // model yet) it read an empty scan list and refused every installed model
  // — e.g. plan validation (validatePlanIdentity) rejecting a valid model
  // pin before any other catalog surface ran. Load like every other entry.
  ensureLoadedLocked();
  const std::string::size_type at = idVersionRef.rfind( '@' );
  const std::string id = at == std::string::npos ? idVersionRef : idVersionRef.substr( 0, at );
  const std::string version = at == std::string::npos ? std::string() : idVersionRef.substr( at + 1 );

  const auto isUnregistered = [ this ]( const ModelInfo &model ) {
    return std::find( mUnregistered.begin(), mUnregistered.end(), model.name ) != mUnregistered.end()
           || std::find( mUnregistered.begin(), mUnregistered.end(), model.stableId() ) != mUnregistered.end();
  };
  std::vector<ModelInfo> matches;
  for ( const auto &model : mRegistered )
  {
    if ( !isUnregistered( model ) && model.stableId() == id )
      matches.push_back( model );
  }
  for ( const auto &model : mModels )
  {
    if ( !isUnregistered( model ) && model.stableId() == id )
      matches.push_back( model );
  }
  if ( matches.empty() )
  {
    if ( error )
      *error = "no model with id '" + id + "' in the registry";
    return std::nullopt;
  }

  auto effectiveVersion = []( const ModelInfo &model ) {
    return model.modelVersion.empty() ? std::string( "0" ) : model.modelVersion;
  };

  if ( version.empty() )
  {
    if ( matches.size() == 1 )
      return matches.front();
    // Bare-id ambiguity: resolve to the lexicographically latest version
    // (deterministic, documented) instead of failing a valid reference.
    const ModelInfo *latest = &matches.front();
    for ( const auto &candidate : matches )
    {
      if ( effectiveVersion( candidate ) > effectiveVersion( *latest ) )
        latest = &candidate;
    }
    return *latest;
  }

  for ( const auto &candidate : matches )
  {
    if ( effectiveVersion( candidate ) == version )
      return candidate;
  }
  if ( error )
  {
    std::string available;
    for ( const auto &candidate : matches )
      available += ( available.empty() ? "" : ", " ) + effectiveVersion( candidate );
    *error = "model '" + id + "' has no version '" + version + "' (available: " + available + ")";
  }
  return std::nullopt;
}

Json::Value ModelCatalog::health( const std::string &idOrName ) const
{
  std::lock_guard<std::mutex> lock( catalogMutex() );
  const auto model = findLocked( idOrName );
  if ( !model )
    return Json::Value( Json::nullValue );
  return healthReportLocked( *model );
}

} // namespace sicnu::operators
