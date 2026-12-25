/***************************************************************************
 * contract_descriptor.cpp — canonical typed contract descriptor (M1)
 ***************************************************************************/
#include "contract_descriptor.h"

#include "agent/harness/jsonio.h"

#include <algorithm>
#include <set>
#include <sstream>

namespace sicnu::contracts {

namespace {

const char *const kCanonicalSchema = "exp.contract.descriptor.v1";

std::string jsonToString( const Json::Value &v )
{
    Json::StreamWriterBuilder b;
    b["indentation"] = "";
    return Json::writeString( b, v );
}

bool parseParam( const std::string &key, const Json::Value &p,
                 ContractParam &out, std::string &error )
{
    if ( !p.isObject() )
    {
        error = "param '" + key + "' is not an object";
        return false;
    }
    // The object key and the embedded "name" field are two spellings of the
    // same fact — a mismatch is a contract bug (consumers index by either).
    if ( p.isMember( "name" ) && ( !p["name"].isString() || p["name"].asString() != key ) )
    {
        error = "param key '" + key + "' != declared name '" +
                p["name"].asString() + "'";
        return false;
    }
    out.name = key;
    // #2314 SP-05-P3-1: every typed read below is guarded — asString()/asDouble()
    // on a mistyped member (object/array for a scalar, string for a number)
    // throws jsoncpp LogicError out of what is meant to be a total validator.
    if ( p.isMember( "type" ) && !p["type"].isString() )
    {
        error = "param '" + key + "' field 'type' must be a string";
        return false;
    }
    if ( p.isMember( "description" ) && !p["description"].isString() )
    {
        error = "param '" + key + "' field 'description' must be a string";
        return false;
    }
    out.type = p.get( "type", "object" ).asString();
    out.description = p.get( "description", "" ).asString();
    if ( p.isMember( "default" ) && !p["default"].isNull() )
    {
        out.hasDefault = true;
        out.defaultValue = jsonToString( p["default"] );
    }
    if ( p.isMember( "enum" ) && p["enum"].isArray() )
        for ( const auto &e : p["enum"] )
        {
            if ( e.isString() )
            {
                out.enumValues.push_back( e.asString() );
            }
            else if ( e.isNumeric() && ( out.type == "integer" || out.type == "number" ) )
            {
                // JSON Schema permits numeric enum domains on numeric types;
                // enumValues is vector<string> so store canonical JSON text.
                out.enumValues.push_back( jsonToString( e ) );
            }
            else
            {
                error = "param '" + key + "' enum members must be strings (or numeric for numeric types)";
                return false;
            }
        }
    if ( p.isMember( "minimum" ) || p.isMember( "maximum" ) )
    {
        out.hasRange = true;
        out.hasMinimum = p.isMember( "minimum" );
        out.hasMaximum = p.isMember( "maximum" );
        if ( out.hasMinimum && !p["minimum"].isNumeric() )
        {
            error = "param '" + key + "' field 'minimum' must be numeric";
            return false;
        }
        if ( out.hasMaximum && !p["maximum"].isNumeric() )
        {
            error = "param '" + key + "' field 'maximum' must be numeric";
            return false;
        }
        if ( out.hasMinimum )
            out.minimum = p["minimum"].asDouble();
        if ( out.hasMaximum )
            out.maximum = p["maximum"].asDouble();
    }
    return true;
}

Json::Value paramToJson( const ContractParam &p )
{
    Json::Value o( Json::objectValue );
    o["name"] = p.name;
    o["type"] = p.type;
    if ( !p.description.empty() )
        o["description"] = p.description;
    if ( p.required )
        o["required"] = true;
    if ( p.hasDefault )
    {
        // #2862: descriptor default values are authored strings, but the
        // bounded reader caps depth and bytes and keeps jsoncpp exceptions
        // in-band — an unparseable default degrades to the documented
        // raw-string fallback instead of escaping the projection.
        Json::Value dv;
        if ( sicnu::jsonio::parseBounded( p.defaultValue, dv, nullptr, 128 ) )
            o["default"] = dv;
        else
            o["default"] = p.defaultValue;
    }
    if ( !p.enumValues.empty() )
    {
        Json::Value arr( Json::arrayValue );
        for ( const auto &e : p.enumValues )
            arr.append( e );
        o["enum"] = arr;
    }
    if ( p.hasRange )
    {
        if ( p.hasMinimum )
            o["minimum"] = p.minimum;
        if ( p.hasMaximum )
            o["maximum"] = p.maximum;
    }
    return o;
}

// Shared reader for one canonical param entry ("params" and "outputs" carry
// the identical shape, and both must survive the toJson round-trip).
void paramFromJson( const Json::Value &p, ContractParam &out )
{
    out.name = p.get( "name", "" ).asString();
    out.type = p.get( "type", "" ).asString();
    out.description = p.get( "description", "" ).asString();
    out.required = p.get( "required", false ).asBool();
    if ( p.isMember( "default" ) )
    {
        out.hasDefault = true;
        out.defaultValue = jsonToString( p["default"] );
    }
    if ( p.isMember( "enum" ) && p["enum"].isArray() )
        for ( const auto &e : p["enum"] )
            out.enumValues.push_back( e.asString() );
    if ( p.isMember( "minimum" ) || p.isMember( "maximum" ) )
    {
        out.hasRange = true;
        out.hasMinimum = p.isMember( "minimum" );
        out.hasMaximum = p.isMember( "maximum" );
        if ( out.hasMinimum )
            out.minimum = p["minimum"].asDouble();
        if ( out.hasMaximum )
            out.maximum = p["maximum"].asDouble();
    }
}

void sortParams( std::vector<ContractParam> &params )
{
    std::sort( params.begin(), params.end(),
               []( const ContractParam &a, const ContractParam &b ) {
                   return a.name < b.name;
               } );
}

} // namespace

bool ContractDescriptor::fromOperatorSchema( const std::string &id,
                                             const Json::Value &schemaRoot,
                                             ContractDescriptor &out,
                                             std::string &error )
{
    out = ContractDescriptor{};
    out.id = id;
    if ( !schemaRoot.isObject() )
    {
        error = "schema root is not an object";
        return false;
    }
    out.title = schemaRoot.get( "title", "" ).asString();
    out.description = schemaRoot.get( "description", "" ).asString();
    out.determinismGrade = schemaRoot.get( "determinismGrade", "" ).asString();

    if ( !schemaRoot.isMember( "properties" ) ||
         !schemaRoot["properties"].isObject() )
    {
        error = "schema root has no properties object";
        return false;
    }
    for ( const auto &key : schemaRoot["properties"].getMemberNames() )
    {
        ContractParam p;
        if ( !parseParam( key, schemaRoot["properties"][key], p, error ) )
            return false;
        out.params.push_back( std::move( p ) );
    }
    if ( schemaRoot.isMember( "required" ) && schemaRoot["required"].isArray() )
        for ( const auto &r : schemaRoot["required"] )
            out.requiredParams.push_back( r.asString() );

    if ( schemaRoot.isMember( "outputs" ) && schemaRoot["outputs"].isObject() )
        for ( const auto &key : schemaRoot["outputs"].getMemberNames() )
        {
            ContractParam p;
            if ( !parseParam( key, schemaRoot["outputs"][key], p, error ) )
                return false;
            out.outputs.push_back( std::move( p ) );
        }

    // Everything outside the canonical set is preserved verbatim.
    static const std::set<std::string> kCanonicalKeys = {
        "$schema",    "title", "description", "type",
        "properties", "required", "outputs",  "determinismGrade",
    };
    for ( const auto &key : schemaRoot.getMemberNames() )
        if ( !kCanonicalKeys.count( key ) )
            out.extensions[key] = schemaRoot[key];

    // Required must reference declared params (dangling = bug).
    for ( const auto &r : out.requiredParams )
    {
        const bool declared = std::any_of(
            out.params.begin(), out.params.end(),
            [&]( const ContractParam &p ) { return p.name == r; } );
        if ( !declared )
        {
            error = "required param '" + r + "' not declared in properties";
            return false;
        }
    }
    // Params listed in required carry the flag (projection consistency).
    for ( auto &p : out.params )
        p.required =
            std::any_of( out.requiredParams.begin(),
                         out.requiredParams.end(),
                         [&]( const std::string &r ) { return r == p.name; } );

    sortParams( out.params );
    sortParams( out.outputs );
    std::sort( out.requiredParams.begin(), out.requiredParams.end() );
    out.requiredParams.erase(
        std::unique( out.requiredParams.begin(), out.requiredParams.end() ),
        out.requiredParams.end() );
    return true;
}

Json::Value ContractDescriptor::toJson() const
{
    Json::Value root( Json::objectValue );
    root["schema"] = kCanonicalSchema;
    root["id"] = id;
    root["kind"] = kind;
    root["title"] = title;
    if ( !description.empty() )
        root["description"] = description;
    if ( !determinismGrade.empty() )
        root["determinismGrade"] = determinismGrade;

    Json::Value paramsJson( Json::arrayValue );
    for ( const auto &p : params )
        paramsJson.append( paramToJson( p ) );
    root["params"] = paramsJson;

    Json::Value outputsJson( Json::arrayValue );
    for ( const auto &p : outputs )
        outputsJson.append( paramToJson( p ) );
    root["outputs"] = outputsJson;

    Json::Value req( Json::arrayValue );
    for ( const auto &r : requiredParams )
        req.append( r );
    root["required"] = req;

    if ( extensions.isObject() && !extensions.empty() )
        root["extensions"] = extensions;
    return root;
}

bool ContractDescriptor::fromCanonicalJson( const Json::Value &json,
                                            ContractDescriptor &out,
                                            std::string &error )
{
    out = ContractDescriptor{};
    if ( !json.isObject() || !json.isMember( "schema" ) ||
         json["schema"].asString() != kCanonicalSchema )
    {
        error = "not an " + std::string( kCanonicalSchema ) + " document";
        return false;
    }
    // #2314 SP-05-P3-10: asString() on a present-but-mistyped member (object/
    // array) throws jsoncpp LogicError out of a validator. Read only what is
    // actually a string; anything else is absent for contract purposes.
    const auto stringMember = []( const Json::Value &root, const char *key, const char *fallback ) -> std::string
    {
        if ( !root.isMember( key ) || !root[key].isString() )
            return fallback;
        return root[key].asString();
    };
    out.id = stringMember( json, "id", "" );
    out.kind = stringMember( json, "kind", "operator" );
    out.title = stringMember( json, "title", "" );
    out.description = stringMember( json, "description", "" );
    out.determinismGrade = stringMember( json, "determinismGrade", "" );

    if ( json.isMember( "params" ) && json["params"].isArray() )
        for ( const auto &p : json["params"] )
        {
            ContractParam cp;
            paramFromJson( p, cp );
            out.params.push_back( std::move( cp ) );
        }
    if ( json.isMember( "outputs" ) && json["outputs"].isArray() )
        for ( const auto &p : json["outputs"] )
        {
            ContractParam cp;
            paramFromJson( p, cp );
            out.outputs.push_back( std::move( cp ) );
        }
    if ( json.isMember( "required" ) && json["required"].isArray() )
        for ( const auto &r : json["required"] )
            out.requiredParams.push_back( r.asString() );
    if ( json.isMember( "extensions" ) )
        out.extensions = json["extensions"];
    return true;
}

std::vector<std::string> ContractDescriptor::paramNames() const
{
    std::vector<std::string> names;
    names.reserve( params.size() );
    for ( const auto &p : params )
        names.push_back( p.name );
    return names;
}

} // namespace sicnu::contracts
