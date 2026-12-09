/***************************************************************************
 * rs_param_validation.cpp — see rs_param_validation.h for the contract.
 ***************************************************************************/
#include "rs_param_validation.h"

#include <charconv>
#include <cmath>
#include <system_error>

namespace sicnu::operators
{

namespace
{

/// Range validation accepts the numeric-string form the schema boundary
/// accepts for Number ports, but only as a strict fully-consumed token.
/// Non-numeric values stay outside this gate (they are type errors, not range
/// violations) exactly as before.
bool numericParameterValue(const Json::Value &value, double &out)
{
    if ( value.isNumeric() )
    {
        out = value.asDouble();
        return true;
    }
    if ( !value.isString() )
        return false;
    const std::string text = value.asString();
    if ( text.empty() )
        return false;
    const char *first = text.data();
    const char *last = first + text.size();
    const auto parsed = std::from_chars(first, last, out);
    return parsed.ec == std::errc() && parsed.ptr == last;
}

} // namespace

// #1578: setRange declarations used to be display-only metadata — 72
// declarations across the operator families were never checked at runtime,
// so an out-of-range knob reached the algorithm (or an otbcli subprocess)
// as an unbounded value instead of a typed InvalidParameter refusal.
void validateDeclaredRanges(const Json::Value &schemaRoot, const Json::Value &params)
{
    if ( !params.isObject() )
        return;
    const Json::Value &properties = schemaRoot["properties"];
    if ( !properties.isObject() )
        return;
    for ( const std::string &name : params.getMemberNames() )
    {
        if ( !properties.isMember( name ) )
            continue;
        const Json::Value &declaration = properties[name];
        const Json::Value &minimum = declaration["minimum"];
        const Json::Value &maximum = declaration["maximum"];
        // minimum and maximum are independent declarations: a schema that
        // declares only one bound still enforces that bound. A hand-written
        // non-numeric bound is a schema defect, not a value refusal — skip
        // that bound rather than letting asDouble() escape as a LogicError.
        const bool hasMinimum = minimum.isNumeric();
        const bool hasMaximum = maximum.isNumeric();
        if ( !hasMinimum && !hasMaximum )
            continue;
        const Json::Value &value = params[name];
        double numeric = 0.0;
        if ( !numericParameterValue(value, numeric) )
            continue;
        const bool below = hasMinimum && numeric < minimum.asDouble();
        const bool above = hasMaximum && numeric > maximum.asDouble();
        // A non-finite numeric string is never inside a finite declared range;
        // comparisons against NaN would otherwise silently pass both tests.
        if ( below || above || !std::isfinite( numeric ) )
        {
            std::string rangeText;
            if ( hasMinimum && hasMaximum )
                rangeText = "[" + std::to_string( minimum.asDouble() ) +
                            "," + std::to_string( maximum.asDouble() ) + "]";
            else if ( hasMinimum )
                rangeText = "minimum " + std::to_string( minimum.asDouble() );
            else
                rangeText = "maximum " + std::to_string( maximum.asDouble() );
            throw RSOperatorError( ErrorCode::InvalidParameter,
                                   "parameter '" + name + "' value " + std::to_string( numeric ) +
                                       " is outside the declared " + rangeText + " range" );
        }
    }
}

} // namespace sicnu::operators
