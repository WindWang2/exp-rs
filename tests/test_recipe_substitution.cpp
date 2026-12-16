/***************************************************************************
 * tests/test_recipe_substitution.cpp — recipe parameter substitution types.
 *
 * `$params` bindings are operator parameter values, not display text. Numeric,
 * boolean, array and object bindings must reach the instantiated plan with
 * their JSON type intact; stringifying them makes typed operator readers such
 * as getDouble/getBool reject otherwise valid recipes.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "agent/harness/recipe_substitution.h"

#include <json/json.h>

TEST_CASE( "recipe params preserve caller JSON types", "[harness][recipe][substitution]" )
{
  Json::Value params( Json::objectValue );
  params["threshold"] = "$params.threshold";
  params["count"] = "$params.count";
  params["enabled"] = "$params.enabled";
  params["qa_bits"] = "$params.qa_bits";
  params["recode"] = "$params.recode";
  params["mode"] = "$params.mode";
  params["missing"] = "$params.missing";

  Json::Value bindings( Json::objectValue );
  bindings["threshold"] = 0.4;
  bindings["count"] = 7;
  bindings["enabled"] = true;
  bindings["qa_bits"].append( 1 );
  bindings["qa_bits"].append( 3 );
  bindings["recode"]["1"] = 10;
  bindings["mode"] = "manual";

  const Json::Value out = sicnu::agent::harness::recipesubst::substituteParams(
    params, Json::Value( Json::objectValue ), Json::Value( Json::objectValue ), bindings );

  REQUIRE( out["threshold"].isDouble() );
  CHECK( out["threshold"].asDouble() == 0.4 );
  REQUIRE( out["count"].isInt() );
  CHECK( out["count"].asInt() == 7 );
  REQUIRE( out["enabled"].isBool() );
  CHECK( out["enabled"].asBool() );
  REQUIRE( out["qa_bits"].isArray() );
  REQUIRE( out["qa_bits"].size() == 2 );
  CHECK( out["qa_bits"][0].asInt() == 1 );
  CHECK( out["qa_bits"][1].asInt() == 3 );
  REQUIRE( out["recode"].isObject() );
  CHECK( out["recode"]["1"].asInt() == 10 );
  CHECK( out["mode"].asString() == "manual" );
  CHECK( out["missing"].isString() );
  CHECK( out["missing"].asString().empty() );
}

TEST_CASE( "recipe output and slot substitution remains path-oriented", "[harness][recipe][substitution]" )
{
  Json::Value params( Json::objectValue );
  params["input"] = "$primary.path";
  params["output"] = "$outputs.mask";
  params["literal"] = "prefix$params.threshold";
  params["untouchedNumber"] = 3;

  Json::Value slots( Json::objectValue );
  slots["primary"] = "/tmp/input.tif";
  Json::Value outputs( Json::objectValue );
  outputs["mask"] = "/tmp/mask.tif";
  Json::Value bindings( Json::objectValue );
  bindings["threshold"] = 0.4;

  const Json::Value out = sicnu::agent::harness::recipesubst::substituteParams(
    params, slots, outputs, bindings );

  CHECK( out["input"].asString() == "/tmp/input.tif" );
  CHECK( out["output"].asString() == "/tmp/mask.tif" );
  CHECK( out["literal"].asString() == "prefix$params.threshold" );
  CHECK( out["untouchedNumber"].asInt() == 3 );
}
