/***************************************************************************
  tests/test_eval_corpus_references.cpp — eval corpus reference substitution.

  The corpus runner must resolve path prefixes such as $tmp/plain.txt instead
  of only the exact $tmp leaf; otherwise text fixtures exist on disk but are
  never read by the case under test.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "eval_corpus_references.h"

#include <json/json.h>

TEST_CASE( "eval reference substitution expands path prefixes", "[harness][corpus]" )
{
  Json::Value node( Json::objectValue );
  node["tmpExact"] = "$tmp";
  node["tmpChild"] = "$tmp/plain.txt";
  node["fixtureExact"] = "$fixture";
  node["fixtureChild"] = "$fixture/nested.txt";
  node["untouched"] = "prefix$tmp/plain.txt";

  sicnu::test::evalcorpus::substituteReferences(
    node, "/case/fixture", "/case/tmp", Json::Value() );

  CHECK( node["tmpExact"].asString() == "/case/tmp" );
  CHECK( node["tmpChild"].asString() == "/case/tmp/plain.txt" );
  CHECK( node["fixtureExact"].asString() == "/case/fixture" );
  CHECK( node["fixtureChild"].asString() == "/case/fixture/nested.txt" );
  CHECK( node["untouched"].asString() == "prefix$tmp/plain.txt" );
}

TEST_CASE( "eval reference substitution keeps previous-output semantics", "[harness][corpus]" )
{
  Json::Value previous( Json::objectValue );
  previous["items"][0]["path"] = "first.tif";
  Json::Value node( Json::objectValue );
  node["whole"] = "$previous";
  node["path"] = "$previous.items[0].path";

  sicnu::test::evalcorpus::substituteReferences(
    node, "/case/fixture", "/case/tmp", previous );

  CHECK( node["whole"]["items"][0]["path"].asString() == "first.tif" );
  CHECK( node["path"].asString() == "first.tif" );
}
