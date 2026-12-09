// src/operators/runtime/inference_plan.cpp — see inference_plan.h.
#include "operators/runtime/inference_plan.h"

#include "geospatial/common.h"

#include "operators/framework/bounded_math.h"
#include "operators/framework/model_readiness.h"
#include "operators/framework/rs_json_params.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/runtime/eo_preflight.h"
#include "operators/runtime/execution_contract.h"

#include "processing/gdal/gdal_dataset_wrapper.h"

#include <gdal.h>

#include <QString>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>

namespace sicnu::operators::runtime
{

namespace
{

const char *rasterOutputModeName( RasterOutputMode mode )
{
  switch ( mode )
  {
    case RasterOutputMode::Probability:
      return "probability";
    case RasterOutputMode::Labels:
      return "labels";
    case RasterOutputMode::Mask:
      return "mask";
    case RasterOutputMode::Confidence:
      return "confidence";
  }
  return "probability";
}

void addFinding( InferencePlan &plan, const std::string &code, const std::string &severity,
                 const std::string &message, const std::string &remediation = {} )
{
  InferencePlanFinding finding;
  finding.code = code;
  finding.severity = severity;
  finding.message = message;
  finding.remediation = remediation;
  plan.findings.push_back( finding );
}

bool hasError( const InferencePlan &plan )
{
  for ( const InferencePlanFinding &finding : plan.findings )
  {
    if ( finding.severity == "error" )
      return true;
  }
  return false;
}

/// Dtype acceptance table, verbatim from the multi-input engine's per-feed
/// check (tile_inference_engine.cpp:3359-3366): the plan must accept exactly
/// what the run accepts.
const std::map<std::string, int> &acceptedInputDtypes()
{
  static const std::map<std::string, int> table = {
    { "float32", GDT_Float32 }, { "float64", GDT_Float64 },
    { "float16", GDT_Float32 }, { "uint16", GDT_UInt16 },
    { "int16", GDT_Int16 },     { "uint8", GDT_Byte },
    { "int32", GDT_Int32 },     { "uint32", GDT_UInt32 },
  };
  return table;
}

/// One read-only input inspection; failure lands as an error finding.
/// @p dtype is the BOUND contract's declared dtype ("" = unspecified) —
/// per-feed for the multi-input lane, the single input contract for the
/// single-input lane.
bool inspectInputRaster( InferencePlan &plan, const std::string &path,
                         const std::string &name, const std::vector<int> &bandSelection,
                         int frames, const std::string &dtype,
                         const std::string &label, InferencePlanInput &input )
{
  GdalDatasetWrapper ds;
  if ( !ds.open( QString::fromStdString( path ) ) )
  {
    addFinding( plan, "plan.input_unreadable", "error",
                "input raster cannot be opened: " + path,
                "verify the path and format before planning an inference" );
    return false;
  }
  input.path = path;
  input.name = name;
  input.width = ds.width();
  input.height = ds.height();
  input.bandCount = ds.bandCount();
  input.crsDeclared = !ds.projection().isEmpty();
  input.frames = frames;
  input.fedBands = bandSelection.empty() ? ds.bandCount()
                                         : static_cast<int>( bandSelection.size() );
  if ( input.bandCount <= 0 )
  {
    addFinding( plan, "plan.input_no_bands", "error",
                "input raster reports no bands: " + path );
    return false;
  }
  for ( int band : bandSelection )
  {
    if ( band < 1 || band > input.bandCount )
    {
      addFinding( plan, "plan.band_out_of_range", "error",
                  "band " + std::to_string( band ) + " out of range (1.."
                      + std::to_string( input.bandCount ) + ")",
                  "adjust the band selection to the raster's band count" );
      return false;
    }
  }
  if ( input.width <= 0 || input.height <= 0 )
  {
    addFinding( plan, "plan.input_empty_grid", "error",
                "input raster has a degenerate grid: " + path );
    return false;
  }
  // Per-feed dtype contract (the engine's per-feed check, verbatim semantics):
  // every fed band's GDAL type must match the declared dtype.
  if ( !dtype.empty() )
  {
    const auto accepted = acceptedInputDtypes().find( dtype );
    if ( accepted == acceptedInputDtypes().end() )
    {
      addFinding( plan, "plan.dtype_unsupported", "error",
                  label + ": manifest declares unsupported input dtype '" + dtype + "'" );
      return false;
    }
    // Check exactly the bands that will be FED (the engine's authority):
    // a [front,back] interval skipped an out-of-order selection and inspected
    // bands that were never fed (#2159 / #1944).
    std::vector<int> fedBands = bandSelection;
    if ( fedBands.empty() )
    {
      fedBands.resize( static_cast<std::size_t>( input.bandCount ) );
      for ( int b = 0; b < input.bandCount; ++b )
        fedBands[static_cast<std::size_t>( b )] = b + 1;
    }
    for ( int band : fedBands )
    {
      if ( ds.bandDataType( band ) != accepted->second )
      {
        addFinding( plan, "plan.dtype_mismatch", "error",
                    label + ": manifest requires input dtype '" + dtype + "' but band "
                      + std::to_string( band ) + " has GDAL type "
                      + std::to_string( ds.bandDataType( band ) ),
                    "convert the raster or update the manifest" );
        return false;
      }
    }
  }
  return true;
}

} // namespace

Json::Value InferencePlanFinding::toJson() const
{
  Json::Value json( Json::objectValue );
  json["code"] = code;
  json["severity"] = severity;
  json["message"] = message;
  if ( !remediation.empty() )
    json["remediation"] = remediation;
  return json;
}

Json::Value InferencePlanInput::toJson() const
{
  Json::Value json( Json::objectValue );
  json["path"] = path;
  if ( !name.empty() )
    json["name"] = name;
  json["width"] = width;
  json["height"] = height;
  json["band_count"] = bandCount;
  json["fed_bands"] = fedBands;
  json["crs_declared"] = crsDeclared;
  if ( frames > 1 )
    json["frames"] = frames;
  return json;
}

std::string InferencePlan::verdictString() const
{
  return verdict == Verdict::Ready ? "ready" : "refused";
}

const InferencePlanFinding *InferencePlan::findingCode( const std::string &code ) const
{
  for ( const InferencePlanFinding &finding : findings )
  {
    if ( finding.code == code )
      return &finding;
  }
  return nullptr;
}

Json::Value InferencePlan::toJson() const
{
  Json::Value json( Json::objectValue );
  json["schema"] = "sicnu.inference.plan/1";
  json["schema_version"] = kSchemaVersion;
  json["verdict"] = verdictString();

  Json::Value model( Json::objectValue );
  model["identity_tag"] = modelIdentityTag;
  model["stable_id"] = modelStableId;
  model["task"] = modelTask;
  model["canonical_task"] = canonicalTask;
  model["framework"] = framework;
  if ( !contentDigest.empty() )
    model["content_digest"] = contentDigest;
  if ( isEnsemble )
  {
    model["is_ensemble"] = true;
    model["ensemble_members"] = ensembleMembers;
  }
  json["model"] = model;

  Json::Value runtime( Json::objectValue );
  runtime["ready"] = runtimeReady;
  runtime["readiness"] = runtimeReadinessName;
  // R29-T01 (WP06): machine-readable refusal class next to the reason.
  runtime["refusal_kind"] = runtimeRefusalName;
  if ( !runtimeReason.empty() )
    runtime["reason"] = runtimeReason;
  if ( !requestedDevice.empty() )
    runtime["requested_device"] = requestedDevice;
  runtime["manifest_device"] = manifestDevice;
  json["runtime"] = runtime;

  Json::Value inputs( Json::arrayValue );
  for ( const InferencePlanInput &input : this->inputs )
    inputs.append( input.toJson() );
  json["inputs"] = inputs;

  Json::Value tiling( Json::objectValue );
  tiling["tile_size"] = tileSize;
  tiling["halo"] = halo;
  tiling["grid_x"] = gridX;
  tiling["grid_y"] = gridY;
  tiling["tiles_planned"] = tilesPlanned;
  tiling["batch_size"] = batchSize;
  tiling["batches_estimated"] = batchesEstimated;
  tiling["fed_channels"] = fedChannels;
  tiling["batch_working_set_mib"] = batchWorkingSetMiB;
  json["tiling"] = tiling;

  Json::Value output( Json::objectValue );
  output["path"] = outputPath;
  output["mode"] = rasterOutputModeName( outputMode );
  output["head_contract_ok"] = headContractOk;
  if ( !headContractNote.empty() )
    output["head_contract_note"] = headContractNote;
  output["detection_lane"] = detectionLane;
  output["scene_classification"] = sceneClassification;
  json["output"] = output;

  Json::Value eo( Json::objectValue );
  eo["applicable"] = eoApplicable;
  eo["enforced_ok"] = eoEnforcedOk;
  eo["advisories"] = eoAdvisoryCount;
  json["eo"] = eo;

  Json::Value findings( Json::arrayValue );
  for ( const InferencePlanFinding &finding : this->findings )
    findings.append( finding.toJson() );
  json["findings"] = findings;
  return json;
}

InferencePlan planModelInference( const ModelExecutionRequest &request )
{
  InferencePlan plan;
  plan.outputPath = request.outputPath;
  plan.requestedDevice = request.deviceToken;
  plan.detectionLane = request.asDetection;
  plan.sceneClassification = request.asSceneClassification;
  plan.outputMode = request.outputMode;

  // --- gate 1 (fast fail, run-seam ordering): input existence --------------
  if ( request.namedInputs.empty() && !params::fileExists( request.inputPath ) )
  {
    addFinding( plan, "plan.input_missing", "error",
                "Input raster not found: " + request.inputPath );
    plan.verdict = InferencePlan::Verdict::Refused;
    return plan;
  }

  // --- gate 2: model resolution + readiness --------------------------------
  std::string errorDetail;
  const ModelInfo model = resolveModelReference( request.modelReference, &errorDetail );
  if ( model.readiness != ModelReadiness::Ready )
  {
    plan.modelIdentityTag = model.identityTag();
    plan.modelStableId = model.stableId();
    plan.modelTask = model.task;
    plan.canonicalTask = sicnu::operators::canonicalEoTask( model.task );
    plan.framework = model.framework;
    plan.manifestDevice = model.runtime.device;
    addFinding( plan, "plan.model_not_ready", "error",
                errorDetail.empty() ? std::string( "model is not ready" ) : errorDetail );
    plan.runtimeReadinessName = modelReadinessName( model.readiness );
    // R29-T01 (WP06): catalog-stage refusal — the runtime verdict was never
    // reached; the typed refusal stays "not evaluated" rather than guessing
    // a runtime class for a catalog condition.
    plan.runtimeRefusalName = "not_evaluated";
    plan.verdict = InferencePlan::Verdict::Refused;
    return plan;
  }
  return planModelInference( request, model );
}

InferencePlan planModelInference( const ModelExecutionRequest &request, const ModelInfo &model )
{
  InferencePlan plan;
  plan.outputPath = request.outputPath;
  plan.requestedDevice = request.deviceToken;
  plan.detectionLane = request.asDetection;
  plan.sceneClassification = request.asSceneClassification;
  plan.outputMode = request.outputMode;

  // Inputs were already existence-checked by the resolving overload; feeds
  // still need the per-path check when callers come in through this entry.
  for ( const NamedRasterFeed &feed : request.namedInputs )
  {
    if ( feed.paths.empty() )
      addFinding( plan, "plan.feed_empty", "error",
                  "named input '" + feed.name + "' provides no raster paths" );
    for ( const std::string &path : feed.paths )
    {
      if ( !params::fileExists( path ) )
        addFinding( plan, "plan.input_missing", "error",
                    "Input raster not found (feed '" + feed.name + "'): " + path );
    }
  }
  if ( request.namedInputs.empty() && !params::fileExists( request.inputPath ) )
    addFinding( plan, "plan.input_missing", "error",
                "Input raster not found: " + request.inputPath );

  // --- model identity ------------------------------------------------------
  plan.modelIdentityTag = model.identityTag();
  plan.modelStableId = model.stableId();
  plan.modelTask = model.task;
  plan.canonicalTask = sicnu::operators::canonicalEoTask( model.task );
  plan.framework = model.framework;
  plan.contentDigest = model.contentDigest;
  plan.manifestDevice = model.runtime.device;
  plan.isEnsemble = model.ensemble.declared;
  plan.ensembleMembers = static_cast<int>( model.ensemble.members.size() );

  // --- gate 3: task intent --------------------------------------------------
  if ( !request.requiredEoTask.empty() && plan.canonicalTask != request.requiredEoTask )
  {
    addFinding( plan, "plan.task_intent_mismatch", "error",
                "model '" + model.name + "' declares task '" + model.task
                  + "' which carries no '" + request.requiredEoTask
                  + "' contract — pick a model whose canonical task matches the operator",
                "fix the manifest task or pick the matching operator" );
  }

  // --- gate 4: runtime/device readiness (run-seam ORDER: ensembles route to
  // their own engine BEFORE this gate — mirror that order, per-member
  // readiness is the ensemble engine's concern, not this static check) ------
  if ( plan.isEnsemble )
  {
    plan.runtimeReady = true;
    plan.runtimeReadinessName = modelReadinessName( ModelReadiness::Ready );
    plan.runtimeRefusalName = runtimeRefusalKindName( RuntimeRefusalKind::None );
    addFinding( plan, "plan.ensemble_route", "info",
                "ensemble model: " + std::to_string( plan.ensembleMembers )
                  + " members execute through the ensemble engine; per-member readiness "
                    "is evaluated there, the grid plan below is the combined skeleton" );
  }
  else
  {
    const ModelHardwareCapabilities hw = ModelRuntimeRegistry::instance().hardware();
    // R29-T01 (WP06): the typed verdict feeds both the readiness name and
    // the refusal kind — the plan document carries the machine-readable
    // class alongside the reason trail.
    const RuntimeReadinessVerdict runtimeVerdict = evaluateRuntimeReadinessTyped( model, hw );
    plan.runtimeReadinessName = modelReadinessName( runtimeVerdict.readiness );
    plan.runtimeRefusalName = runtimeRefusalKindName( runtimeVerdict.refusal );
    plan.runtimeReason = runtimeVerdict.reason;
    plan.runtimeReady = runtimeVerdict.readiness == ModelReadiness::Ready;
    if ( !plan.runtimeReady )
      addFinding( plan, "plan.runtime_not_ready", "error",
                  "Model '" + model.name + "' cannot execute: " + runtimeVerdict.reason );
  }

  // --- gate 5: lane incompatibilities --------------------------------------
  if ( !request.namedInputs.empty() && request.asDetection )
    addFinding( plan, "plan.detection_multi_input_unsupported", "error",
                "detection decode runs on the single-input path — multi-input "
                  "detection heads are not wired yet" );
  if ( request.asSceneClassification && ( request.asDetection || !request.namedInputs.empty() ) )
    addFinding( plan, "plan.scene_lane_conflict", "error",
                "scene classification runs the single-input path — it classifies "
                  "ONE scene in ONE forward pass" );

  // --- gate 6: contract wiring + feature cube (the shared predicates) ------
  try
  {
    rejectUnwiredContracts( model, request.namedInputs );
  }
  catch ( const RSOperatorError &error )
  {
    addFinding( plan, "plan.contract_unwired", "error", error.message(),
                "provide the named feeds the model contract demands" );
  }
  if ( request.namedInputs.empty() )
  {
    try
    {
      preflightFeatureCube( model, request.inputPath );
    }
    catch ( const RSOperatorError &error )
    {
      addFinding( plan, "plan.feature_cube_mismatch", "error", error.message() );
    }
  }

  // --- gate 7: device token parsability ------------------------------------
  RequestedDevice device;
  if ( !request.deviceToken.empty() && !RequestedDevice::parse( request.deviceToken, &device ) )
  {
    addFinding( plan, "plan.device_unparsable", "error",
                "device '" + request.deviceToken + "' is not parsable (supported: cpu, "
                  "cuda, cuda:N, auto)" );
  }

  // --- gate 7b: detection knob bounds (the run seam's own [0,1]/(0,1]) ------
  if ( request.asDetection && request.confOverride > 1.0 )
    addFinding( plan, "plan.conf_bounds", "error",
                "conf must be in [0, 1] (declared " + std::to_string( request.confOverride )
                  + ")" );
  if ( request.asDetection && request.nmsIouOverride >= 0.0
       && ( request.nmsIouOverride <= 0.0 || request.nmsIouOverride > 1.0 ) )
    addFinding( plan, "plan.nms_bounds", "error",
                "nms_iou must be in (0, 1] (declared "
                  + std::to_string( request.nmsIouOverride ) + ")" );

  // --- gate 8: input grids (read-only open; no pixels touched) -------------
  // Feed→contract binding mirrors runMultiInput's resolution exactly: named
  // feeds match by contract name (a duplicate binding is a typed refusal,
  // an unmatched name is a typed refusal), unnamed feeds bind positionally.
  int primaryWidth = 0;
  int primaryHeight = 0;
  int fedChannels = 0;
  bool gridsOk = true;
  if ( !request.namedInputs.empty() )
  {
    // Multi-input feed arity: the engine refuses a feed count different from
    // the model's declared input count; the plan must say the same up front.
    if ( request.namedInputs.size() != model.inputs.size() )
      addFinding( plan, "plan.contract_unwired", "error",
                  "multi-input model declares " + std::to_string( model.inputs.size() )
                    + " inputs but the request provides "
                    + std::to_string( request.namedInputs.size() ) + " feeds" );
    std::vector<std::size_t> boundContracts( request.namedInputs.size(), 0 );
    const auto bindContract = [ &model, &plan, &boundContracts ]( std::size_t feedIndex,
                                                 const std::string &feedName,
                                                 std::size_t *contractIndex )
    {
      if ( feedName.empty() )
      {
        *contractIndex = feedIndex; // positional
        return;
      }
      for ( std::size_t c = 0; c < model.inputs.size(); ++c )
      {
        if ( !model.inputs[c].name.empty() && model.inputs[c].name == feedName )
        {
          for ( std::size_t g = 0; g < feedIndex; ++g )
          {
            if ( boundContracts[g] == c )
            {
              addFinding( plan, "plan.contract_unwired", "error",
                          "two feeds share the input name '" + feedName + "'" );
              return;
            }
          }
          *contractIndex = c;
          return;
        }
      }
      const std::string declared = model.inputs.empty() || model.inputs[0].name.empty()
                                     ? std::string( "<unnamed>" )
                                     : model.inputs[0].name;
      addFinding( plan, "plan.contract_unwired", "error",
                  "feed '" + feedName + "' matches no declared model input (declared: "
                      + declared + "...)" );
    };
    for ( std::size_t f = 0; f < request.namedInputs.size(); ++f )
    {
      const NamedRasterFeed &feed = request.namedInputs[f];
      if ( feed.paths.empty() )
      {
        addFinding( plan, "plan.feed_empty", "error",
                    "named input '" + feed.name + "' provides no raster paths" );
        gridsOk = false;
        continue;
      }
      std::size_t contractIndex = 0;
      bindContract( f, feed.name, &contractIndex );
      const ModelInputContract *contract =
        contractIndex < model.inputs.size() ? &model.inputs[contractIndex] : nullptr;
      // Frame axis, exactly as the engine resolves it: dynamic-T (sequence
      // collapse) takes the PROVIDED count; otherwise the DECLARED
      // temporal_length (0 = single frame).
      const bool dynamicT =
        contract && contract->temporalCollapse == "sequence" && contract->temporalDynamic;
      const int declaredFrames =
        dynamicT ? static_cast<int>( feed.paths.size() )
                 : ( contract && contract->temporalLength > 0 ? contract->temporalLength : 1 );
      // Frame arity gates the engine enforces before any read — including the
      // DYNAMIC sequence lane (>=2 frames, and the same hard frame bound).
      if ( dynamicT && feed.paths.size() < 2 )
        addFinding( plan, "plan.feed_frame_arity", "error",
                    "feed '" + feed.name + "' declares a dynamic sequence input but "
                      "provides fewer than 2 frames" );
      if ( declaredFrames > kMaxTemporalFrames )
        addFinding( plan, "plan.feed_frame_arity", "error",
                    "feed '" + feed.name + "': " + std::to_string( declaredFrames )
                      + " temporal frames exceed the temporal lane bound of "
                      + std::to_string( kMaxTemporalFrames ) );
      if ( contract && !dynamicT )
      {
        const int temporalLength = contract->temporalLength;
        const std::string missingPolicy =
          contract->missingTimestep.empty() ? std::string( "refuse" ) : contract->missingTimestep;
        if ( static_cast<int>( feed.paths.size() ) > temporalLength && temporalLength > 0 )
          addFinding( plan, "plan.feed_frame_arity", "error",
                      "feed '" + feed.name + "' provides "
                        + std::to_string( feed.paths.size() )
                        + " frames but the input contract declares temporal_length "
                        + std::to_string( temporalLength ) );
        if ( temporalLength >= 2 && static_cast<int>( feed.paths.size() ) == 1
             && missingPolicy != "zero" )
          addFinding( plan, "plan.feed_frame_arity", "error",
                      "feed '" + feed.name + "' provides 1 frame but the input contract "
                        "declares temporal_length " + std::to_string( temporalLength )
                        + " and missing_timestep=refuse (declare missing_timestep=zero to "
                          "fill missing frames explicitly)" );
      }
      const std::string &firstPath = feed.paths.front();
      InferencePlanInput input;
      if ( inspectInputRaster( plan, firstPath, feed.name, feed.bands, declaredFrames,
                               contract ? contract->dtype : std::string(),
                               feed.name.empty() ? std::string( "input" )
                                                 : std::string( "feed '" + feed.name + "'" ),
                               input ) )
      {
        // Per-feed band_roles arity (the engine's per-feed check).
        if ( contract && !contract->bandRoles.empty()
             && contract->bandRoles.size() != static_cast<std::size_t>( input.fedBands ) )
          addFinding( plan, "plan.band_roles_arity", "error",
                      "feed '" + feed.name + "': manifest declares "
                        + std::to_string( contract->bandRoles.size() ) + " band roles but "
                        + std::to_string( input.fedBands ) + " bands are fed" );
        // Per-feed EFFECTIVE preprocess arity (M3 override or global).
        const ModelPreprocessContract &feedPre =
          contract && contract->preprocessDeclared ? contract->preprocess : model.preprocess;
        if ( feedPre.normalize == "mean_std" )
        {
          if ( !feedPre.mean.empty()
               && feedPre.mean.size() != static_cast<std::size_t>( input.fedBands ) )
            addFinding( plan, "plan.preprocess_channel_mismatch", "error",
                        "feed '" + feed.name + "': preprocess.mean declares "
                          + std::to_string( feedPre.mean.size() ) + " channels but "
                          + std::to_string( input.fedBands ) + " bands are fed" );
          if ( !feedPre.stdv.empty()
               && feedPre.stdv.size() != static_cast<std::size_t>( input.fedBands ) )
            addFinding( plan, "plan.preprocess_channel_mismatch", "error",
                        "feed '" + feed.name + "': preprocess.std declares "
                          + std::to_string( feedPre.stdv.size() ) + " channels but "
                          + std::to_string( input.fedBands ) + " bands are fed" );
        }
        const std::int64_t channels64 =
          static_cast<std::int64_t>( input.fedBands ) * declaredFrames;
        if ( channels64 > CV_CN_MAX )
          addFinding( plan, "plan.channels_over_limit", "error",
                      "feed '" + feed.name + "': bands × temporal_length = "
                        + std::to_string( channels64 ) + " channels but cv::Mat supports at most "
                        + std::to_string( CV_CN_MAX ),
                      "declare input.bands to select a subset" );
        fedChannels = std::max( fedChannels, static_cast<int>( channels64 ) );
        if ( primaryWidth == 0 )
        {
          primaryWidth = input.width;
          primaryHeight = input.height;
        }
        else if ( input.width != primaryWidth || input.height != primaryHeight )
        {
          addFinding( plan, "plan.feed_grid_difference", "info",
                      "feed '" + feed.name + "' declares a different grid ("
                        + std::to_string( input.width ) + "×" + std::to_string( input.height )
                        + ") than the primary feed (" + std::to_string( primaryWidth ) + "×"
                        + std::to_string( primaryHeight )
                        + ") — the engine verifies co-registration (and pre-aligns when the "
                          "contract allows) at run time" );
        }
        plan.inputs.push_back( input );
      }
      else
      {
        gridsOk = false;
      }
    }
  }
  else
  {
    // Inspect into a LOCAL first: emplacing the entry before the inspection
    // left a fully-defaulted pseudo input (empty path, zero geometry) in
    // plan.inputs — and serialized into the plan document — whenever the
    // raster failed to open.
    InferencePlanInput singleInput;
    if ( inspectInputRaster( plan, request.inputPath, {}, request.bands, 1,
                             model.input.dtype.empty() ? std::string() : model.input.dtype,
                             std::string( "input" ), singleInput ) )
    {
      plan.inputs.push_back( singleInput );
      primaryWidth = plan.inputs.front().width;
      primaryHeight = plan.inputs.front().height;
      fedChannels = plan.inputs.front().fedBands;
      if ( fedChannels > CV_CN_MAX )
        addFinding( plan, "plan.channels_over_limit", "error",
                    "input selection carries " + std::to_string( fedChannels )
                      + " bands but cv::Mat supports at most " + std::to_string( CV_CN_MAX ),
                    "declare input.bands to select a subset" );
    }
    else
    {
      gridsOk = false;
    }
  }

  // --- gate 9: single-input contracts the run seam enforces -----------------
  // (multi-input per-feed roles/preprocess arity live in gate 8, mirroring
  // the engine's per-feed checks)
  if ( request.namedInputs.empty() && gridsOk )
  {
    if ( !model.inputs.empty() && model.inputs[0].preprocessDeclared )
      addFinding( plan, "plan.preprocess_override_unsupported", "error",
                  "inputs[0].preprocess override is only executed by the multi-input "
                    "engine (named_inputs); a single-input model must declare its "
                    "preprocessing in the global preprocess section" );
    if ( model.preprocess.pad > 0 || !std::isnan( model.preprocess.clampMin )
         || !std::isnan( model.preprocess.clampMax ) )
      addFinding( plan, "plan.multimodal_only_knob", "error",
                  "preprocess.pad / clamp_min / clamp_max are executed by the multi-input "
                    "engine (runMultiInput); this single-input model must drop them from the "
                    "manifest to run here" );
    if ( !model.input.bandRoles.empty()
         && model.input.bandRoles.size()
              != static_cast<std::size_t>( plan.inputs.front().fedBands ) )
      addFinding( plan, "plan.band_roles_arity", "error",
                  "model manifest declares " + std::to_string( model.input.bandRoles.size() )
                    + " band roles but " + std::to_string( plan.inputs.front().fedBands )
                    + " bands are fed",
                  "pass an explicit band list or fix the manifest" );
    const ModelPreprocessContract &pre = model.preprocess;
    if ( pre.normalize == "mean_std" && fedChannels > 0 )
    {
      if ( !pre.mean.empty() && pre.mean.size() != static_cast<std::size_t>( fedChannels ) )
        addFinding( plan, "plan.preprocess_channel_mismatch", "error",
                    "preprocess.mean declares " + std::to_string( pre.mean.size() )
                      + " channels but " + std::to_string( fedChannels )
                      + " bands are fed" );
      if ( !pre.stdv.empty() && pre.stdv.size() != static_cast<std::size_t>( fedChannels ) )
        addFinding( plan, "plan.preprocess_channel_mismatch", "error",
                    "preprocess.std declares " + std::to_string( pre.stdv.size() )
                      + " channels but " + std::to_string( fedChannels )
                      + " bands are fed" );
    }
  }

  // --- gate 9b: lane-specific contracts (detection / scene) ------------------
  if ( request.asDetection && !request.asSceneClassification )
  {
    // DetectionTileEngine::checkContract, mirrored statically.
    if ( !model.output.detectionDeclared )
      addFinding( plan, "plan.detection_contract_missing", "error",
                  "model '" + model.name + "' has no output.detection contract — it cannot "
                    "run as detection" );
    else
    {
      if ( const std::string detectionError = model.output.detection.validate();
           !detectionError.empty() )
        addFinding( plan, "plan.detection_contract_invalid", "error", detectionError );
      if ( model.preprocess.resize != "to_input" || model.input.width <= 0
           || model.input.height <= 0 )
        addFinding( plan, "plan.detection_contract_invalid", "error",
                    "detection models must declare preprocess.resize=to_input with "
                      "input.width/height (the head decodes boxes in the fixed input frame)" );
    }
  }
  if ( request.asSceneClassification )
  {
    if ( model.output.classes.empty() )
      addFinding( plan, "plan.scene_contract_invalid", "error",
                  "scene classification requires output.classes in the manifest" );
    if ( model.output.tensorNames.size() > 1 )
      addFinding( plan, "plan.scene_contract_invalid", "error",
                  "scene classification consumes ONE head; this manifest declares "
                    + std::to_string( model.output.tensorNames.size() ) + " tensor names" );
    const std::string confidenceSemantics =
      model.output.heads.empty() ? std::string() : model.output.heads.front().confidence;
    if ( confidenceSemantics == "distance" )
      addFinding( plan, "plan.scene_contract_invalid", "error",
                  "head confidence semantics 'distance' is not a classification "
                    "distribution — scene classification refuses it" );
  }

  // --- gate 10: unified execution contract (R30-T02 WP01) -------------------
  // ONE resolver (execution_contract.cpp) answers for the plan AND the
  // engines: resolved output mode and blend, postprocess (morphology /
  // calibration) execution, preprocess lane support and the multi-input
  // restrictions. The plan maps its violations onto findings; the engines
  // throw the first one — the two sides can no longer drift apart (the
  // historical plan-side copies of these gates diverged from the engines in
  // both directions: an inverted morphology refusal and engine-only
  // feather+pad / single-input pad refusals).
  const InferenceLane contractLane =
    !request.namedInputs.empty()      ? InferenceLane::MultiInputRaster
    : request.asDetection             ? InferenceLane::Detection
    : request.asSceneClassification   ? InferenceLane::SceneClassification
                                      : InferenceLane::SingleInputRaster;
  const ResolvedExecutionContract contract =
    resolveExecutionContract( model, contractLane, request.outputMode, request.blend );
  if ( !request.asDetection && !request.asSceneClassification )
    plan.outputMode = contract.outputMode;
  for ( const ContractViolation &violation : contract.violations )
  {
    addFinding( plan, violation.code, "error", violation.message, violation.remediation );
    if ( violation.code == "plan.head_contract_violation"
         || violation.code == "plan.output_mode_unsupported" )
    {
      plan.headContractOk = false;
      plan.headContractNote = violation.message;
    }
  }

  // --- gate 11: EO domain contract (metadata only) --------------------------
  // Lane fidelity: the raster lane enforces per input, the multi-input lane
  // enforces per feed PATH with the bound contract, the scene lane enforces
  // on its scene window — the DETECTION lane never enforces EO.
  if ( model.eo.declared && !request.asDetection )
  {
    plan.eoApplicable = true;
    const auto enforceOne = [ & ]( const std::string &path, const std::vector<int> &bands,
                                   const ModelInputContract *contract )
    {
      try
      {
        const EoPreflightReport eo = enforceEoPreflight( model, path, bands, contract );
        plan.eoAdvisoryCount += static_cast<int>( eo.advisories.size() );
      }
      catch ( const RSOperatorError &error )
      {
        plan.eoEnforcedOk = false;
        addFinding( plan, "plan.eo_contract_violation", "error", error.message(),
                    "feed an input matching the manifest eo contract (calibration / "
                    "wavelength windows / grid family)" );
      }
      catch ( const geo::GeoError &error )
      {
        // The EO inspector's own metadata reads may fail before any contract
        // verdict — the run seam surfaces that as its typed refusal.
        plan.eoEnforcedOk = false;
        addFinding( plan, "plan.eo_contract_violation", "error",
                    std::string( "eo preflight could not inspect the input: " ) + error.what(),
                    "verify the input raster opens and carries the declared metadata" );
      }
    };
    if ( !request.namedInputs.empty() )
    {
      const auto contractFor = [ &model ]( std::size_t feedIndex,
                                           const std::string &feedName ) -> const ModelInputContract *
      {
        for ( const ModelInputContract &contract : model.inputs )
        {
          if ( !contract.name.empty() && contract.name == feedName )
            return &contract;
        }
        return feedIndex < model.inputs.size() ? &model.inputs[feedIndex] : nullptr;
      };
      for ( std::size_t f = 0; f < request.namedInputs.size(); ++f )
      {
        const ModelInputContract *contract = contractFor( f, request.namedInputs[f].name );
        for ( const std::string &path : request.namedInputs[f].paths )
          enforceOne( path, request.namedInputs[f].bands, contract );
      }
    }
    else
    {
      enforceOne( request.inputPath, request.bands, nullptr );
    }
    if ( plan.eoApplicable && plan.eoAdvisoryCount > 0 && plan.eoEnforcedOk )
      addFinding( plan, "plan.eo_advisories", "info",
                  std::to_string( plan.eoAdvisoryCount )
                    + " EO preflight advisories recorded (non-enforced observations)" );
  }

  // (R30-T02 WP01: the former gates 11b/12 — derived-path postprocess and
  // blend contracts — are subsumed by the unified resolver at gate 10 above.
  // The old gate 11b inverted the morphology rule: it refused morphology on
  // the Labels/Mask products it actually executes on and passed the
  // Probability stack the engines silently skip it on.)

  // --- grid / batch plan (the engine's own static planners) -----------------
  plan.fedChannels = fedChannels;
  if ( request.asSceneClassification )
  {
    // The scene lane is ONE forward pass over the scene window — a tile grid
    // would be fiction, so the plan reports none. The scene bounds are still
    // planned (they are refusals the run enforces).
    addFinding( plan, "plan.scene_single_pass", "info",
                "scene classification runs one forward pass — no tile grid applies" );
    if ( gridsOk && primaryWidth > 0 && primaryHeight > 0 )
    {
      constexpr long long kMaxScenePixels = 2048LL * 2048LL;
      constexpr long long kMaxSceneFloats = 33554432LL; // 128 MiB float32 samples
      if ( static_cast<long long>( primaryWidth ) * primaryHeight > kMaxScenePixels )
        addFinding( plan, "plan.scene_bounds", "error",
                    "scene classification feeds the whole raster as ONE window; input is "
                      + std::to_string( primaryWidth ) + "x" + std::to_string( primaryHeight )
                      + " px which exceeds the 4194304 px scene bound — feed a chip or "
                        "resampled scene, or use the tiled operators for full rasters" );
      if ( static_cast<long long>( primaryWidth ) * primaryHeight * fedChannels
           > kMaxSceneFloats )
        addFinding( plan, "plan.scene_bounds", "error",
                    "scene window " + std::to_string( primaryWidth ) + "x"
                      + std::to_string( primaryHeight ) + " x " + std::to_string( fedChannels )
                      + " bands exceeds the scene sample bound (33554432 floats) — reduce "
                        "the bands fed or the scene size" );
    }
  }
  else if ( gridsOk && primaryWidth > 0 && primaryHeight > 0 )
  {
    const ModelHardwareCapabilities hw = ModelRuntimeRegistry::instance().hardware();
    const int tileSize =
      std::min( TileInferenceEngine::effectiveTileSize( model ),
                std::max( primaryWidth, primaryHeight ) );
    plan.tileSize = tileSize;
    plan.halo = std::max( 0, TileInferenceEngine::effectiveHalo( model ) );
    // R30-T02 (WP08) + R1-1: the grid axes AND their product are computed in
    // int64 — the int adds/multiplies overflow before any check on a giant
    // virtual raster, exactly where the engine refuses typed.
    {
      const std::int64_t gridX64 =
        ( static_cast<std::int64_t>( primaryWidth ) + tileSize - 1 ) / tileSize;
      const std::int64_t gridY64 =
        ( static_cast<std::int64_t>( primaryHeight ) + tileSize - 1 ) / tileSize;
      const std::int64_t tiles64 = gridX64 * gridY64;
      if ( tiles64 > static_cast<std::int64_t>( std::numeric_limits<int>::max() ) )
      {
        addFinding( plan, "plan.tile_count_overflow", "error",
                    "the tile grid over this raster needs " + std::to_string( tiles64 )
                      + " tiles (raster " + std::to_string( primaryWidth ) + "x"
                      + std::to_string( primaryHeight ) + " at tile " + std::to_string( tileSize )
                      + " px), above the schedulable bound of 2147483647",
                    "raise the tile size or crop the raster extent" );
        plan.tilesPlanned = std::numeric_limits<int>::max();
      }
      else
        plan.tilesPlanned = static_cast<int>( tiles64 );
      if ( tiles64 <= static_cast<std::int64_t>( std::numeric_limits<int>::max() ) )
      {
        // Safe to narrow: the bounded product bounds each axis (other >= 1).
        plan.gridX = static_cast<int>( gridX64 );
        plan.gridY = static_cast<int>( gridY64 );
      }
      else
      {
        // Refused verdict carries saturated axes, never a wrapped value.
        plan.gridX = std::numeric_limits<int>::max();
        plan.gridY = std::numeric_limits<int>::max();
      }
    }
    // R30-T02 (WP07): a pending batch holds ONE window PER FEED — the batch
    // budget and the working-set estimate account the SUM of the feeds'
    // stacked channels (bands × temporal frames), not the largest feed.
    std::int64_t workingSetChannels = 0;
    for ( const InferencePlanInput &input : plan.inputs )
      workingSetChannels +=
        static_cast<std::int64_t>( std::max( 1, input.fedBands ) ) * std::max( 1, input.frames );
    if ( workingSetChannels <= 0 )
      workingSetChannels = std::max( 1, fedChannels );
    int batchSize = TileInferenceEngine::effectiveBatchSize(
      model, hw, tileSize, static_cast<int>( std::min<std::int64_t>(
                           workingSetChannels, std::numeric_limits<int>::max() ) ) );
    if ( request.batchSizeOverride > 0 )
      batchSize = std::min( batchSize, request.batchSizeOverride );
    plan.batchSize = std::max( 1, batchSize );
    plan.batchesEstimated =
      ( static_cast<std::int64_t>( plan.tilesPlanned ) + plan.batchSize - 1 ) / plan.batchSize;
    // Window admission budget (checkedWindowSide / checkedWindowFloats): the
    // engine refuses an oversized window BEFORE any allocation; the plan
    // mirrors the same arithmetic so a refusal never arrives mid-run.
    const int halo = plan.halo;
    const int pad = std::max( 0, model.preprocess.pad );
    const std::int64_t windowSide =
      static_cast<std::int64_t>( tileSize ) + 2 * halo + 2 * pad;
    if ( windowSide > kMaxWindowPx )
      addFinding( plan, "plan.window_budget", "error",
                  "the inference window side tile+2*halo+2*pad = " + std::to_string( tileSize )
                    + "+2*" + std::to_string( halo ) + "+2*" + std::to_string( pad ) + " = "
                    + std::to_string( windowSide ) + " px exceeds the window bound of "
                    + std::to_string( kMaxWindowPx ) + " px",
                  "reduce tile_size, halo or preprocess.pad" );
    else
    {
      const std::int64_t windowFloats = windowSide * windowSide * fedChannels;
      if ( windowFloats > static_cast<std::int64_t>( kMaxWindowFloats ) )
        addFinding( plan, "plan.window_budget", "error",
                    "the inference window needs " + std::to_string( windowFloats )
                      + " float elements (side " + std::to_string( windowSide ) + " × channels "
                      + std::to_string( fedChannels ) + "), above the "
                      + std::to_string( kMaxWindowFloats )
                      + "-element window budget",
                    "reduce tile_size, halo, preprocess.pad or the fed channel count" );
    }
    // Working-set estimate (R30-T02 WP07, aligned with the engine): one
    // batch of float32 FED WINDOWS (tile + 2·halo + 2·pad per side), one per
    // feed, input + OUTPUT planes. R31-T01 WP17: the output term is the
    // declared head channels (classes × tensor names + uncertainty), the
    // same basis the engine's effectiveBatchSize gate and
    // RsInferenceOperator::estimateExecution admit on — a many-class head
    // no longer reports a working set its own batch gate contradicts.
    // Heads that declare no channels keep the historical 2× input bundle
    // (disclosed: no honest plane count exists there). Estimate only —
    // providers may stage more; resize-to-input changes the model-side
    // geometry, not the raster I/O side.
    const int declaredOutChannels = TileInferenceEngine::declaredOutputChannels( model );
    const double workingSetPlanes =
      declaredOutChannels > 0
        ? static_cast<double>( workingSetChannels )
            + static_cast<double>( declaredOutChannels )
        : 2.0 * static_cast<double>( workingSetChannels );
    const double windowBytes = static_cast<double>( windowSide ) * windowSide
                               * workingSetPlanes * 4.0;
    plan.batchWorkingSetMiB = plan.batchSize * windowBytes / ( 1024.0 * 1024.0 );
    // An ensemble executes every member over the same grid: the combined
    // tile count is the member skeleton times the member count (computed in
    // int64 — R2-F2: the skeleton may already be saturated at INT_MAX by the
    // tile-count refusal above, and the int multiply then wrapped).
    if ( plan.isEnsemble )
    {
      const auto saturated = []( std::int64_t value ) {
        return value > static_cast<std::int64_t>( std::numeric_limits<int>::max() )
                 ? std::numeric_limits<int>::max()
                 : static_cast<int>( value );
      };
      plan.tilesPlanned =
        saturated( static_cast<std::int64_t>( plan.tilesPlanned ) * plan.ensembleMembers );
      plan.batchesEstimated =
        saturated( static_cast<std::int64_t>( plan.batchesEstimated ) * plan.ensembleMembers );
    }
  }

  plan.verdict = hasError( plan ) ? InferencePlan::Verdict::Refused : InferencePlan::Verdict::Ready;
  return plan;
}

// ---------------------------------------------------------------------------
Json::Value InferenceQualitySummary::toJson() const
{
  Json::Value json( Json::objectValue );
  json["schema"] = "sicnu.inference.quality/1";
  json["schema_version"] = kSchemaVersion;

  Json::Value coverage( Json::objectValue );
  coverage["tiles_planned"] = tilesPlanned;
  coverage["tiles_processed"] = tilesProcessed;
  coverage["tiles_skipped_nodata"] = tilesSkippedNoData;
  coverage["tile_coverage_ratio"] = tileCoverageRatio;
  coverage["grid_complete"] = gridComplete;
  coverage["batch_reductions"] = batchReductions;
  json["coverage"] = coverage;

  Json::Value product( Json::objectValue );
  product["out_bands"] = outBands;
  product["out_width"] = outWidth;
  product["out_height"] = outHeight;
  if ( isDetection )
  {
    product["raw_detections"] = rawDetections;
    product["detections_kept"] = detectionsKept;
    product["suppression_ratio"] = suppressionRatio;
  }
  json["product"] = product;

  if ( hasClassDistribution )
  {
    Json::Value distribution( Json::objectValue );
    Json::Value counts( Json::arrayValue );
    for ( long long count : classPixelCounts )
      counts.append( static_cast<Json::Int64>( count ) );
    distribution["class_pixel_counts"] = counts;
    distribution["classified_pixel_ratio"] = classifiedPixelRatio;
    distribution["dominant_class"] = dominantClass;
    json["distribution"] = distribution;
  }

  Json::Value eo( Json::objectValue );
  eo["preflight_present"] = eoPreflightPresent;
  eo["advisories"] = eoAdvisoryCount;
  json["eo"] = eo;

  Json::Value notes( Json::arrayValue );
  for ( const InferencePlanFinding &note : this->notes )
    notes.append( note.toJson() );
  json["notes"] = notes;
  return json;
}

InferenceQualitySummary summarizeInferenceQuality( const ModelExecutionResult &result )
{
  const bool rasterRun =
    result.rasterStats.tilesPlanned > 0 || result.rasterStats.tilesProcessed > 0;
  const bool detectionRun =
    result.detectionStats.tilesPlanned > 0 || result.detectionStats.tilesProcessed > 0;
  if ( !rasterRun && !detectionRun )
    throw RSOperatorError( ErrorCode::InvalidInputData,
                           "quality summary needs raster or detection stats — this result "
                           "carries neither (was the run finished?)" );

  InferenceQualitySummary summary;
  if ( detectionRun )
  {
    const DetectionTileStats &stats = result.detectionStats;
    summary.isDetection = true;
    summary.tilesPlanned = stats.tilesPlanned;
    summary.tilesProcessed = stats.tilesProcessed;
    summary.batchReductions = stats.batchReductions;
    summary.outWidth = stats.rasterWidth;
    summary.outHeight = stats.rasterHeight;
    summary.rawDetections = stats.rawDetections;
    summary.detectionsKept = stats.detectionsKept;
    summary.suppressionRatio =
      stats.rawDetections > 0
        ? 1.0 - static_cast<double>( stats.detectionsKept ) / stats.rawDetections
        : 0.0;
    if ( stats.rawDetections == 0 && stats.tilesProcessed > 0 )
    {
      InferencePlanFinding note;
      note.code = "quality.detection_empty";
      note.severity = "info";
      note.message = "the model produced no detections on any processed tile";
      note.remediation = "verify the confidence threshold against the model contract";
      summary.notes.push_back( note );
    }
  }
  else
  {
    const TileInferenceStats &stats = result.rasterStats;
    summary.tilesPlanned = stats.tilesPlanned;
    summary.tilesProcessed = stats.tilesProcessed;
    summary.tilesSkippedNoData = stats.tilesSkippedNoData;
    summary.batchReductions = stats.batchReductions;
    summary.outBands = stats.outBands;
    summary.outWidth = stats.outWidth;
    summary.outHeight = stats.outHeight;
    if ( !stats.classPixelCounts.empty() )
    {
      summary.hasClassDistribution = true;
      summary.classPixelCounts = stats.classPixelCounts;
      long long total = 0;
      long long best = 0;
      for ( std::size_t i = 0; i < stats.classPixelCounts.size(); ++i )
      {
        total += stats.classPixelCounts[i];
        if ( stats.classPixelCounts[i] > best )
        {
          best = stats.classPixelCounts[i];
          summary.dominantClass = static_cast<int>( i );
        }
      }
      const double pixels =
        static_cast<double>( stats.outWidth ) * static_cast<double>( stats.outHeight );
      summary.classifiedPixelRatio = pixels > 0 ? total / pixels : 0.0;
    }
    // EO presence: single-input lanes record an OBJECT report, multi-input
    // lanes an ARRAY of per-feed reports — anything non-null is presence.
    if ( !stats.eoPreflight.isNull() )
    {
      summary.eoPreflightPresent = true;
      if ( stats.eoPreflight.isObject() )
      {
        const Json::Value advisories = stats.eoPreflight.get( "advisories", Json::Value() );
        summary.eoAdvisoryCount =
          advisories.isArray() ? static_cast<int>( advisories.size() ) : 0;
      }
      else if ( stats.eoPreflight.isArray() )
      {
        for ( const Json::Value &entry : stats.eoPreflight )
        {
          const Json::Value advisories =
            entry.get( "report", Json::Value() ).get( "advisories", Json::Value() );
          if ( advisories.isArray() )
            summary.eoAdvisoryCount += static_cast<int>( advisories.size() );
        }
      }
    }
    // R29-T01 (WP09): an all-NoData product must READ as one. Every planned
    // tile skipped (or a Labels/Mask product with zero classified pixels)
    // is a valid, grid-complete run whose OUTPUT carries no information —
    // the detection lane has quality.detection_empty; this is the raster
    // counterpart, so consumers do not have to re-derive it from counts.
    const bool allTilesSkipped =
      stats.tilesProcessed == 0 && stats.tilesSkippedNoData > 0;
    const bool nothingClassified =
      summary.hasClassDistribution && summary.classifiedPixelRatio == 0.0;
    if ( allTilesSkipped || nothingClassified )
    {
      InferencePlanFinding note;
      note.code = "quality.raster_empty";
      note.severity = "warning";
      note.message =
        allTilesSkipped
          ? "every planned tile was skipped as all-nodata — the output raster is "
            "entirely NoData"
          : "the derived product classified zero pixels — the output is entirely NoData";
      note.remediation =
        "check the input rasters' NoData declarations and the model's "
        "min_valid_coverage/quality masks; an all-NoData input cannot be classified";
      summary.notes.push_back( note );
    }
  }

  if ( summary.tilesPlanned > 0 )
    summary.tileCoverageRatio =
      static_cast<double>( summary.tilesProcessed ) / summary.tilesPlanned;
  summary.gridComplete =
    summary.tilesProcessed + summary.tilesSkippedNoData == summary.tilesPlanned;
  if ( !summary.gridComplete )
  {
    InferencePlanFinding note;
    note.code = "quality.grid_incomplete";
    note.severity = "warning";
    note.message = "processed (" + std::to_string( summary.tilesProcessed ) + ") + skipped ("
                 + std::to_string( summary.tilesSkippedNoData ) + ") != planned ("
                 + std::to_string( summary.tilesPlanned ) + ") — tiles were lost, not skipped";
    note.remediation = "re-run and compare; report the run id if the loss reproduces";
    summary.notes.push_back( note );
  }
  if ( summary.batchReductions > 0 )
  {
    InferencePlanFinding note;
    note.code = "quality.oom_ladder_fired";
    note.severity = "info";
    note.message = std::to_string( summary.batchReductions )
                 + " batch reduction(s) fired during the run (OOM ladder)";
    note.remediation = "lower the batch cap or free device memory to avoid retry latency";
    summary.notes.push_back( note );
  }
  return summary;
}

} // namespace sicnu::operators::runtime
