// src/processing/framework/atomic_algorithm_adapter.cpp
#include "atomic_algorithm_adapter.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include <charconv>
#include <cmath>
#include <system_error>
#include <unordered_set>

namespace sicnu::processing {

namespace {

/// Maps a schema type string to a DataType ("number"/"integer"/"boolean"/
/// "string"/"object"/"array").
DataType typeStringToDataType( const std::string &tStr )
{
  if ( tStr == "number" ) return DataType::Numeric;
  if ( tStr == "integer" ) return DataType::Integer;
  if ( tStr == "boolean" ) return DataType::Boolean;
  if ( tStr == "object" ) return DataType::Json;
  // X-AG-06: nested array items (e.g. sar_network_inversion's [master,slave]
  // epoch pairs) degraded silently to String, teaching agents to pass string
  // arrays. Any is the honest degradation — the enum cannot express nesting.
  if ( tStr == "array" ) return DataType::Any;
  return DataType::String;
}

/// Maps a ui-type/format hint ("raster"/"vector"/"table") to a DataType.
DataType uiTypeToDataType( const std::string &uiType )
{
  if ( uiType == "raster" ) return DataType::Raster;
  if ( uiType == "vector" ) return DataType::Vector;
  if ( uiType == "table" ) return DataType::Table;
  return DataType::String;
}

/// Canonical scalar default formatting shared by input and output ports.
/// Integer-looking doubles use the integer spelling; fractional doubles use
/// shortest-round-trip formatting rather than std::to_string's fixed six
/// decimals, so the two descriptor surfaces cannot drift apart.
std::string defaultValueToString( const Json::Value &value )
{
  if ( value.isString() )
    return value.asString();
  if ( value.isInt64() || value.isUInt64() || value.isInt() || value.isUInt() )
    return std::to_string( value.asInt64() );
  if ( value.isBool() )
    return value.asBool() ? "true" : "false";
  if ( value.isNumeric() )
  {
    const double d = value.asDouble();
    if ( std::floor( d ) == d )
      return std::to_string( static_cast<long long>( d ) );
    char buffer[64];
    const auto converted = std::to_chars( buffer, buffer + sizeof( buffer ), d );
    if ( converted.ec == std::errc() )
      return std::string( buffer, converted.ptr );
    return std::to_string( d );
  }
  return {};
}

/// Applies schema constraints (minimum/maximum/array/x-rs-contract) shared by
/// input and output ports.
void applyConstraints( PortDescriptor &port, const Json::Value &pObj )
{
  if ( pObj.isMember( "minimum" ) && pObj["minimum"].isNumeric() )
  {
    port.hasMinimum = true;
    port.minimum = pObj["minimum"].asDouble();
  }
  if ( pObj.isMember( "maximum" ) && pObj["maximum"].isNumeric() )
  {
    port.hasMaximum = true;
    port.maximum = pObj["maximum"].asDouble();
  }
  if ( pObj.isMember( "minItems" ) && pObj["minItems"].isInt() )
  {
    port.hasMinItems = true;
    port.minItems = pObj["minItems"].asInt();
  }
  if ( pObj.isMember( "maxItems" ) && pObj["maxItems"].isInt() )
  {
    port.hasMaxItems = true;
    port.maxItems = pObj["maxItems"].asInt();
  }
  if ( pObj.isMember( "x-rs-contract" ) && pObj["x-rs-contract"].isObject() )
    port.rsContract = pObj["x-rs-contract"];
}

/// Parses the name/displayName/description common to input and output ports.
void applyCommonPortFields( PortDescriptor &port, const std::string &key,
                            const Json::Value &pObj )
{
  port.name = key;
  if ( pObj.isMember( "title" ) && pObj["title"].isString() )
    port.displayName = pObj["title"].asString();
  else
    port.displayName = key;

  if ( pObj.isMember( "description" ) && pObj["description"].isString() )
    port.description = pObj["description"].asString();
}

/// Builds a PortDescriptor for a single declared output ("outputs" object
/// member in the root schema). Output ports are produced by the operator, so
/// they are never required as parameters.
PortDescriptor buildOutputPort( const std::string &key, const Json::Value &oObj,
                                const Json::Value &parameter )
{
  PortDescriptor port;
  applyCommonPortFields( port, key, oObj );

  const bool isFileOutput =
    oObj.isMember( "SicnuFileRole" ) && oObj["SicnuFileRole"].isString()
    && oObj["SicnuFileRole"].asString() == "output";
  const bool pathString = oObj["type"].isString() && oObj["type"].asString() == "string";
  // Legacy raster/vector helpers carry an input-file role even when used in
  // outputs. A marked destination parameter is also an explicit file contract
  // for older operators whose matching output port is a plain string.
  const bool legacyFileOutput = pathString && oObj["SicnuFileRole"].isString()
    && oObj["SicnuFileRole"].asString() == "input" && oObj["format"].isString()
    && ( oObj["format"].asString() == "raster" || oObj["format"].asString() == "vector"
         || oObj["format"].asString() == "table" );
  const bool fileDestination = pathString && parameter.isObject()
    && parameter["SicnuFileRole"].isString() && parameter["SicnuFileRole"].asString() == "output";
  port.producesFile = isFileOutput || legacyFileOutput || fileDestination;
  if ( oObj.isMember( "SicnuFileRole" ) && oObj["SicnuFileRole"].isString() )
    port.fileRole = oObj["SicnuFileRole"].asString();

  // Semantic ui-type hints ("raster"/"vector"/"table") win.
  if ( oObj.isMember( "x-ui-type" ) && oObj["x-ui-type"].isString() )
  {
    port.type = uiTypeToDataType( oObj["x-ui-type"].asString() );
  }
  else if ( isFileOutput && oObj.isMember( "format" ) && oObj["format"].isString() )
  {
    // File-typed output with a concrete format ("tif"/"csv"/"shp"/...).
    const std::string fmt = oObj["format"].asString();
    port.fileFormat = fmt;
    port.type = dataTypeFromFileFormat( fmt );
  }
  else if ( isFileOutput )
  {
    // Output declared as a file without a concrete format — assume raster
    // (the historical default for this platform's operators).
    port.type = DataType::Raster;
  }
  else if ( oObj.isMember( "format" ) && oObj["format"].isString()
            && ( oObj["format"].asString() == "raster"
                 || oObj["format"].asString() == "vector"
                 || oObj["format"].asString() == "table" ) )
  {
    // makeRasterParam/makeVectorParam-style outputs carry format="raster"
    // with SicnuFileRole="input" (the helper's generic role); treat them as
    // the semantic data kind they name.
    port.type = uiTypeToDataType( oObj["format"].asString() );
  }
  else if ( oObj.isMember( "type" ) && oObj["type"].isString()
            && oObj["type"].asString() == "array" )
  {
    // Array output (e.g. endmember matrix) — type the items when declared.
    port.isArray = true;
    if ( oObj.isMember( "items" ) && oObj["items"].isObject()
         && oObj["items"].isMember( "type" ) && oObj["items"]["type"].isString() )
      port.itemType = typeStringToDataType( oObj["items"]["type"].asString() );
    else
      port.itemType = DataType::String;
    port.type = port.itemType;
  }
  else if ( oObj.isMember( "type" ) && oObj["type"].isString() )
  {
    port.type = typeStringToDataType( oObj["type"].asString() );
  }
  else
  {
    port.type = DataType::String;
  }

  if ( port.fileFormat.empty() && fileDestination && parameter["format"].isString() )
    port.fileFormat = parameter["format"].asString();

  if ( oObj.isMember( "default" ) )
    port.defaultValue = defaultValueToString( oObj["default"] );

  applyConstraints( port, oObj );
  return port;
}

} // namespace

AlgorithmDescriptor AlgorithmDescriptorBuilder::buildFromRsOperator( const operators::RSOperator &op )
{
  AlgorithmDescriptor desc;
  desc.id = op.name();
  desc.displayName = op.displayName();
  desc.group = op.group();
  desc.description = op.description();

  Json::Value meta = op.metadata();
  // Every operator declares a large-raster memory policy (default full_raster).
  meta["memoryPolicy"] = memoryPolicyName( op.memoryPolicy() );
  // Every operator declares its numeric reproducibility grade (ADR 0124,
  // default bit_exact): visible to GUI, CLI, MCP tools, and agents through
  // the same metadata surface.
  meta["determinism"] = determinismGradeName( op.determinism() );
  // largeRasterSafe derives from the memory policy: streaming and
  // multipass_streaming operators are safe on large rasters.
  const operators::RSOperatorMemoryPolicy policy = op.memoryPolicy();
  const bool largeRasterSafe = ( policy == operators::RSOperatorMemoryPolicy::Streaming
                                 || policy == operators::RSOperatorMemoryPolicy::MultiPassStreaming
                                 || policy == operators::RSOperatorMemoryPolicy::GlobalReductionStreaming
                                 || policy == operators::RSOperatorMemoryPolicy::ExternalMemoryStreaming
                                 || policy == operators::RSOperatorMemoryPolicy::ExternalProcess );
  meta["largeRasterSafe"] = largeRasterSafe;
  // Declared execution-resource estimate (tile size / RAM / disk), when the
  // operator quantifies its large-raster behavior (ADR 0117).
  Json::Value estimate = op.executionEstimate();
  // Neighborhood streaming kernels advertise their halo so the agent surface
  // and the memory planner see the same per-tile window widening.
  if ( const int halo = op.streamingHaloPixels(); halo > 0 )
  {
    if ( !estimate.isObject() )
      estimate = Json::Value( Json::objectValue );
    estimate["haloPixels"] = halo;
  }
  if ( estimate.isObject() && !estimate.empty() )
    meta["execution"] = std::move( estimate );
  desc.agentMetadata = AgentMetadata::fromJson( meta );

  Json::Value schema = op.schema();
  std::unordered_set<std::string> requiredSet;
  bool hasRequiredList = false;
  if ( schema.isObject() && schema.isMember( "required" ) && schema["required"].isArray() )
  {
    hasRequiredList = true;
    for ( const auto &req : schema["required"] )
    {
      if ( req.isString() )
      {
        requiredSet.insert( req.asString() );
      }
    }
  }

  if ( schema.isObject() && schema.isMember( "properties" ) && schema["properties"].isObject() )
  {
    const auto &props = schema["properties"];
    for ( const auto &key : props.getMemberNames() )
    {
      const auto &pObj = props[key];
      PortDescriptor pDesc;
      applyCommonPortFields( pDesc, key, pObj );
      // An explicit per-property boolean is the more specific declaration:
      // "required": false must override a key that also appears in the root
      // required array, not be silently promoted back to required.
      pDesc.required = ( pObj.isMember( "required" ) && pObj["required"].isBool() )
                         ? pObj["required"].asBool()
                         : requiredSet.count( key ) > 0;

      if ( pObj.isMember( "x-ui-type" ) && pObj["x-ui-type"].isString() )
      {
        pDesc.type = uiTypeToDataType( pObj["x-ui-type"].asString() );
      }
      else if ( pObj.isMember( "format" ) && pObj["format"].isString() )
      {
        // Formats are concrete driver extensions as often as semantic words:
        // tif/img/ntf are rasters and shp/geojson/gml are vectors just as
        // format="raster"/"vector" is. Keep the declared format on the port
        // and reuse the single authority in algorithm_descriptor.cpp.
        const std::string fmt = pObj["format"].asString();
        pDesc.fileFormat = fmt;
        pDesc.type = dataTypeFromFileFormat( fmt );
      }
      else if ( pObj.isMember( "type" ) && pObj["type"].isString() )
      {
        const std::string tStr = pObj["type"].asString();
        if ( tStr == "array" )
        {
          pDesc.isArray = true;
          if ( pObj.isMember( "items" ) && pObj["items"].isObject()
               && pObj["items"].isMember( "type" ) && pObj["items"]["type"].isString() )
            pDesc.itemType = typeStringToDataType( pObj["items"]["type"].asString() );
          else
            pDesc.itemType = DataType::String;
          pDesc.type = pDesc.itemType;
        }
        else
        {
          pDesc.type = typeStringToDataType( tStr );
        }
      }

      if ( pObj.isMember( "enum" ) && pObj["enum"].isArray() )
      {
        pDesc.type = DataType::Enum;
        for ( const auto &item : pObj["enum"] )
        {
          if ( item.isString() )
            pDesc.enumOptions.push_back( item.asString() );
        }
      }

      if ( pObj.isMember( "default" ) )
        pDesc.defaultValue = defaultValueToString( pObj["default"] );

      if ( pObj.isMember( "SicnuFileRole" ) && pObj["SicnuFileRole"].isString() )
        pDesc.fileRole = pObj["SicnuFileRole"].asString();

      applyConstraints( pDesc, pObj );
      desc.inputs.push_back( pDesc );
    }
  }

  // Real outputs: operators declare them in the root schema "outputs" object
  // (makeRootSchema). Statistics-only and multi-output operators must not be
  // described as a single Raster port.
  if ( schema.isObject() && schema.isMember( "outputs" ) && schema["outputs"].isObject() )
  {
    const auto &outs = schema["outputs"];
    const auto &properties = schema["properties"];
    for ( const auto &key : outs.getMemberNames() )
    {
      const auto &oObj = outs[key];
      if ( !oObj.isObject() )
        continue;
      desc.outputs.push_back( buildOutputPort( key, oObj,
        properties.isObject() ? properties[key] : Json::Value() ) );
    }
  }

  // Backward-compatible fallback: an empty outputs OBJECT keeps the legacy
  // single-file convention. An explicit null declares no file/report outputs
  // and must not synthesize a publishable raster.
  if ( desc.outputs.empty()
       && !( schema.isObject() && schema.isMember( "outputs" ) && schema["outputs"].isNull() ) )
  {
    PortDescriptor outPort;
    outPort.name = "output";
    outPort.displayName = "Output Dataset";
    outPort.type = DataType::Raster;
    outPort.producesFile = true;
    desc.outputs.push_back( outPort );
  }

  return desc;
}

RsOperatorAdapter::RsOperatorAdapter( std::unique_ptr<operators::RSOperator> op )
  : mOp( std::move( op ) )
{
  if ( mOp )
  {
    mDesc = AlgorithmDescriptorBuilder::buildFromRsOperator( *mOp );
  }
}

std::string RsOperatorAdapter::algorithmId() const
{
  return mOp ? mOp->name() : "";
}

AlgorithmDescriptor RsOperatorAdapter::descriptor() const
{
  return mDesc;
}

Json::Value AtomicAlgorithmAdapter::estimateExecution( const Json::Value & /*params*/ ) const
{
  // Default: unknown/auto. Adapters whose algorithm can quantify the working
  // set from parameters override this with an overflow-safe dynamic estimate.
  return Json::Value( Json::objectValue );
}

Json::Value RsOperatorAdapter::estimateExecution( const Json::Value &params ) const
{
  if ( !mOp ) return Json::Value( Json::objectValue );
  return mOp->estimateExecution( params );
}

Json::Value RsOperatorAdapter::execute( const Json::Value &params, ProgressCallback progressCb,
                                        std::function<bool()> isCancelledFn )
{
  if ( !mOp ) return Json::Value( Json::objectValue );

  operators::RSOperatorContext ctx;
  if ( progressCb )
  {
    ctx.setProgressCallback( [progressCb]( double progress, const std::string &message ) {
      progressCb( static_cast<int>( progress * 100.0 ), message );
    } );
  }
  // External cancel bridge: the operator's cooperative cancellation
  // (ctx.throwIfCancelled() / ctx.isCancelled()) now observes the caller's
  // cancel predicate (e.g. JobEngine/TaskCenter cancel flag) mid-run, not
  // only once before execution.
  if ( isCancelledFn )
  {
    ctx.setCancelCallback( isCancelledFn );
  }
  if ( ctx.isCancelled() )
  {
    throw operators::RSOperatorError( operators::ErrorCode::Cancelled,
                                      "Cancelled before run: " + mOp->name() );
  }

  // The adapter is the production funnel for operator execution (main,
  // job adapter, dispatcher) and calls run() directly — apply the schema
  // range gate here too (#1578), same as RSOperator::execute() does.
  // validateParams is an inline header delegation to the core leaf, so
  // it stays resolvable from this lib (which links the leaf, not the
  // operators .so).
  mOp->validateParams( params );
  return mOp->run( params, ctx );
}

} // namespace sicnu::processing
