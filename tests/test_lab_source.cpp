// test_lab_source.cpp — lab directory scan + lab-registry resolution
#include <random>
#include <catch2/catch_test_macros.hpp>

#include "recipes/lab_source.h"

#include <filesystem>
#include <fstream>

using namespace sicnu::recipes;
namespace fs = std::filesystem;

namespace {

void write( const fs::path &path, const std::string &content )
{
  fs::create_directories( path.parent_path() );
  std::ofstream out( path, std::ios::binary );
  out << content;
}

const char *kSimpleLab = R"({
  "spec_version": 2, "id": "lab01_image_enhancement", "title": "Enhancement",
  "title_zh": "增强", "objective": "o",
  "steps": [{"title": "Stretch", "title_zh": "拉伸", "description_zh": "…",
             "operator_id": "rs:contrast_stretch", "params": {"input": "data/x.tif"}}]
})";

const char *kWrapper = R"({
  "spec_version": 2, "id": "lab12_sar_processing", "title": "SAR Processing",
  "title_zh": "SAR", "objective": "wrapper"
})";

const char *kD3 = R"({
  "schema": "sicnu.labspec.v1", "id": "lab9_sar_processing", "version": 1,
  "title": "SAR 实验", "theme": "sar",
  "objectives": ["o"], "principles": [], "data": {"spec_ref": "data/spec.json"},
  "pipeline": {"ref": "p.json"}, "operators": [],
  "steps": [{"id": "s1", "title": "定标", "operator_id": "rs:sar_calibrate"}],
  "grading_ref": {}, "expected_results": [], "questions": []
})";

} // namespace

TEST_CASE( "Directory scan loads D2 labs in canonical order", "[labsrc]" )
{
  const fs::path dir = fs::temp_directory_path() / "labsrc_plain";
  fs::remove_all( dir );
  write( dir / "lab01_image_enhancement.lab.json", kSimpleLab );

  std::vector<LabDocumentError> errors;
  const auto entries = loadLabDirectory( dir.string(), "", errors );
  REQUIRE( errors.empty() );
  REQUIRE( entries.size() == 1 );
  REQUIRE( entries[0].canonicalId == "lab01_image_enhancement" );
  REQUIRE( entries[0].document.steps.size() == 1 );
  REQUIRE( !entries[0].resolvedViaRegistry );
}

TEST_CASE( "Registry resolves step-less wrappers to their D3 source", "[labsrc]" )
{
  const fs::path root = fs::temp_directory_path() / "labsrc_registry";
  fs::remove_all( root );
  const fs::path labs = root / "data" / "labs";

  write( labs / "lab12_sar_processing.lab.json", kWrapper );
  write( labs / "lab9_sar_processing.labspec.json", kD3 );
  write( labs / "lab-registry.json", R"({
    "schema": "sicnu.lab-registry/1",
    "canonical": {
      "lab12_sar_processing": {
        "source": "data/labs/lab9_sar_processing.labspec.json",
        "aliases": ["lab9_sar_processing"]
      }
    }
  })" );

  std::vector<LabDocumentError> errors;
  const auto entries =
    loadLabDirectory( labs.string(), ( labs / "lab-registry.json" ).string(), errors );
  REQUIRE( errors.empty() );

  // Exactly ONE entry: the D3 file is consumed by the wrapper, not listed twice.
  REQUIRE( entries.size() == 1 );
  const LabSourceEntry &e = entries[0];
  REQUIRE( e.canonicalId == "lab12_sar_processing" );
  REQUIRE( e.resolvedViaRegistry );
  REQUIRE( e.document.steps.size() == 1 );
  REQUIRE( e.document.steps[0].operatorId == "rs:sar_calibrate" );
  // Wrapper metadata (canonical id + zh title) wins; D3 steps survive.
  REQUIRE( e.document.id == "lab12_sar_processing" );
  REQUIRE( e.document.titleZh == "SAR" );
  REQUIRE( e.document.sourcePath.find( "lab9_sar_processing.labspec.json" ) !=
           std::string::npos );
}

TEST_CASE( "A registered D3 alias does not compile beside its canonical stepped lab", "[labsrc]" )
{
  struct TempRootGuard
  {
    fs::path root;
    explicit TempRootGuard( const std::string &tag )
      : root( fs::temp_directory_path() /
              ( tag + "_" + std::to_string( std::random_device{}() ) ) )
    {
      fs::remove_all( root );
      fs::create_directories( root );
    }
    ~TempRootGuard() { std::error_code ec; fs::remove_all( root, ec ); }
  } tempGuard( "labsrc_alias_duplicate" );
  const fs::path root = tempGuard.root;
  const fs::path labs = root / "data" / "labs";

  const std::string steppedWrapper = std::string( kSimpleLab ).replace(
    std::string( kSimpleLab ).find( "lab01_image_enhancement" ),
    std::string( "lab01_image_enhancement" ).size(), "lab12_sar_processing" );
  write( labs / "lab12_sar_processing.lab.json", steppedWrapper );
  write( labs / "lab9_sar_processing.labspec.json", kD3 );
  write( labs / "lab-registry.json", R"({
    "schema": "sicnu.lab-registry/1",
    "canonical": {
      "lab12_sar_processing": {
        "source": "data/labs/lab9_sar_processing.labspec.json",
        "aliases": ["lab9_sar_processing"]
      }
    }
  })" );

  std::vector<LabDocumentError> errors;
  const auto entries =
    loadLabDirectory( labs.string(), ( labs / "lab-registry.json" ).string(), errors );
  REQUIRE( errors.empty() );
  REQUIRE( entries.size() == 1 );
  CHECK( entries[0].canonicalId == "lab12_sar_processing" );
  CHECK( entries[0].sourcePath.find( "lab12_sar_processing.lab.json" ) != std::string::npos );
}

TEST_CASE( "Step-less wrapper without registry stays an explicit gap", "[labsrc]" )
{
  struct TempDirGuard
  {
    fs::path dir;
    explicit TempDirGuard( const std::string &tag )
      : dir( fs::temp_directory_path() /
             ( tag + "_" + std::to_string( std::random_device{}() ) ) )
    {}
    ~TempDirGuard() { std::error_code ec; fs::remove_all( dir, ec ); }
  } tempGuard( "labsrc_noreg" );
  const fs::path dir = tempGuard.dir;
  write( dir / "lab12_sar_processing.lab.json", kWrapper );

  std::vector<LabDocumentError> errors;
  const auto entries = loadLabDirectory( dir.string(), "", errors );
  REQUIRE( entries.size() == 1 );
  REQUIRE( entries[0].document.steps.empty() );
  REQUIRE( !entries[0].resolvedViaRegistry );
}

TEST_CASE( "Standalone D3 file not in registry compiles under its own id", "[labsrc]" )
{
  const fs::path dir = fs::temp_directory_path() / "labsrc_d3solo";
  fs::remove_all( dir );
  write( dir / "lab9_sar_processing.labspec.json", kD3 );

  std::vector<LabDocumentError> errors;
  const auto entries = loadLabDirectory( dir.string(), "", errors );
  REQUIRE( entries.size() == 1 );
  REQUIRE( entries[0].canonicalId == "lab9_sar_processing" );
}

TEST_CASE( "Unreadable/invalid files are typed errors, not aborts", "[labsrc]" )
{
  const fs::path dir = fs::temp_directory_path() / "labsrc_bad";
  fs::remove_all( dir );
  write( dir / "lab01_image_enhancement.lab.json", kSimpleLab );
  write( dir / "bad.lab.json", "{ not json" );

  std::vector<LabDocumentError> errors;
  const auto entries = loadLabDirectory( dir.string(), "", errors );
  REQUIRE( entries.size() == 1 );
  REQUIRE( errors.size() == 1 );
  REQUIRE( errors[0].path.find( "bad.lab.json" ) != std::string::npos );
}

TEST_CASE( "Missing directory yields empty scan without crash", "[labsrc]" )
{
  std::vector<LabDocumentError> errors;
  const auto entries = loadLabDirectory( "/nonexistent/dir", "", errors );
  REQUIRE( entries.empty() );
}

TEST_CASE( "Oversize lab-registry degrades to absent, not a slurp", "[labsrc][r14e]" )
{
  // #1648 (R14-E audit F5): a >16 MiB registry file reads as absent — the
  // same typed degradation as a corrupt one. The wrapper stays an explicit
  // step-less gap and the D3 source ships standalone under its own id.
  const fs::path root = fs::temp_directory_path() / "labsrc_registry_oversize";
  fs::remove_all( root );
  const fs::path labs = root / "data" / "labs";
  write( labs / "lab12_sar_processing.lab.json", kWrapper );
  write( labs / "lab9_sar_processing.labspec.json", kD3 );
  {
    std::ofstream out( labs / "lab-registry.json", std::ios::binary );
    const std::string chunk( 1024 * 1024, 'x' );
    for ( int i = 0; i < 17; ++i )
      out << chunk;
  }

  std::vector<LabDocumentError> errors;
  const auto entries =
    loadLabDirectory( labs.string(), ( labs / "lab-registry.json" ).string(), errors );
  REQUIRE( errors.empty() );
  REQUIRE( entries.size() == 2 );
  // Sorted by canonical id: the unresolved wrapper first, the standalone D3 second.
  REQUIRE( entries[0].canonicalId == "lab12_sar_processing" );
  REQUIRE( entries[0].document.steps.empty() );
  REQUIRE_FALSE( entries[0].resolvedViaRegistry );
  REQUIRE( entries[1].canonicalId == "lab9_sar_processing" );
  REQUIRE( entries[1].document.steps.size() == 1 );
  fs::remove_all( root );
}

TEST_CASE( "Over-deep lab-registry degrades to absent, not a throw", "[labsrc][r14e]" )
{
  // #1607: jsoncpp THROWS out of parse() on a stackLimit violation, and
  // lab-registry.json is untrusted scan input — the parse must degrade to
  // "registry absent" instead of escaping loadLabDirectory().
  const fs::path root = fs::temp_directory_path() / "labsrc_registry_deep";
  fs::remove_all( root );
  const fs::path labs = root / "data" / "labs";
  write( labs / "lab12_sar_processing.lab.json", kWrapper );
  write( labs / "lab9_sar_processing.labspec.json", kD3 );
  {
    std::string deep;
    for ( int i = 0; i < 400; ++i )
      deep += "{\"a\":";
    deep += "1";
    for ( int i = 0; i < 400; ++i )
      deep += "}";
    write( labs / "lab-registry.json", deep );
  }

  std::vector<LabDocumentError> errors;
  const auto entries =
    loadLabDirectory( labs.string(), ( labs / "lab-registry.json" ).string(), errors );
  REQUIRE( errors.empty() );
  REQUIRE( entries.size() == 2 );
  REQUIRE( entries[0].canonicalId == "lab12_sar_processing" );
  REQUIRE( entries[0].document.steps.empty() );
  REQUIRE_FALSE( entries[0].resolvedViaRegistry );
  fs::remove_all( root );
}

TEST_CASE( "Registry cannot resolve a source outside the repository", "[labsrc]" )
{
  struct ContainmentRootGuard
  {
    fs::path base;
    ContainmentRootGuard()
      : base( fs::temp_directory_path() /
              ( "labsrc_containment_" + std::to_string( std::random_device{}() ) ) )
    {
      fs::create_directories( base );
    }
    ~ContainmentRootGuard() { std::error_code ec; fs::remove_all( base, ec ); }
  } containmentGuard;
  const fs::path root = containmentGuard.base / "root";
  const fs::path outside = containmentGuard.base / "labsrc_registry_outside.labspec.json";
  const fs::path labs = root / "data" / "labs";
  write( labs / "lab12_sar_processing.lab.json", kWrapper );
  write( outside, kD3 );
  write( labs / "lab-registry.json", R"({
    "schema": "sicnu.lab-registry/1",
    "canonical": {
      "lab12_sar_processing": { "source": "../labsrc_registry_outside.labspec.json" }
    }
  })" );

  std::vector<LabDocumentError> errors;
  const auto entries =
    loadLabDirectory( labs.string(), ( labs / "lab-registry.json" ).string(), errors );
  REQUIRE( entries.size() == 1 );
  CHECK( entries[0].document.steps.empty() );
  CHECK_FALSE( entries[0].resolvedViaRegistry );
  REQUIRE( errors.size() == 1 );
  CHECK( errors[0].reason.find( "unresolved_registry_source" ) != std::string::npos );
}
