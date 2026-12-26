// scripts/dev/regen_scientific_recipes.cpp — regenerator for the committed
// scientific recipes (data/agent/scientific_recipes/lab.<id>.json).
//
// The recipe compiler has no CLI entry point in this tree (the
// sicnu_recipe_compile mentioned by older docs never landed): the only in-tree
// executors of compileLabToRecipe + serializeRecipe against the shipped labs
// are the Catch2 drift gates. This helper mirrors
// tests/test_recipe_equivalence.cpp exactly — same lab loader
// (loadLabDirectory), same operator catalog (SidecarOperatorCatalog over the
// two shipped sidecar directories), same compiler and same deterministic
// serializer — so its bytes are the bytes the drift gate demands.
//
// It is deliberately outside the build graph: compile it on demand against the
// already-built recipe library (see docs/development/derived-data.md):
//
//   g++ -std=c++20 $(pkg-config --cflags jsoncpp) -I<repo>/src \
//       <repo>/scripts/dev/regen_scientific_recipes.cpp -o /tmp/regen_scientific_recipes \
//       <build>/src/recipes/libsicnu_recipes.a -ljsoncpp
//
// Usage: regen_scientific_recipes <repo-root> [--check]
//   default   recompile every committed lab.<id>.json in place (unchanged
//             files are left untouched)
//   --check   compare only: list drifted artifacts, exit 1 when any differs
//             (the drift gate's verdict), exit 0 when fresh. Never writes.
//
// Exit codes: 0 ok / 1 drift (--check) / 2 usage / 3 committed artifact has
// no shipped lab / 4 compile errors / 5 write failure. Nothing is invented:
// a missing lab or a failing compile is a manual-merge signal, not drift.

#include <recipes/lab_document.h>
#include <recipes/lab_source.h>
#include <recipes/provider_interfaces.h>
#include <recipes/recipe_compiler.h>
#include <recipes/recipe_diagnostics.h>
#include <recipes/scientific_recipe.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace sicnu::recipes;
namespace fs = std::filesystem;

namespace
{

std::string readFileBytes( const fs::path &path )
{
  std::ifstream in( path, std::ios::binary );
  std::stringstream buffer;
  buffer << in.rdbuf();
  return buffer.str();
}

} // namespace

int main( int argc, char **argv )
{
  if ( argc < 2 )
  {
    std::cerr << "usage: regen_scientific_recipes <repo-root> [--check]\n";
    return 2;
  }
  bool checkOnly = false;
  for ( int i = 2; i < argc; ++i )
  {
    const std::string arg = argv[i];
    if ( arg == "--check" )
      checkOnly = true;
    else
    {
      std::cerr << "usage: regen_scientific_recipes <repo-root> [--check]\n";
      return 2;
    }
  }
  const std::string root = argv[1];
  if ( root.rfind( "--", 0 ) == 0 ) // the repo root was omitted
  {
    std::cerr << "usage: regen_scientific_recipes <repo-root> [--check]\n";
    return 2;
  }
  const fs::path artifactsDir = fs::path( root ) / "data/agent/scientific_recipes";
  if ( !fs::is_directory( artifactsDir ) )
  {
    std::cerr << "artifacts dir missing: " << artifactsDir << "\n";
    return 2;
  }

  std::vector<LabDocumentError> errors;
  const std::vector<LabSourceEntry> entries =
    loadLabDirectory( root + "/data/labs", root + "/data/labs/lab-registry.json", errors );
  for ( const auto &err : errors )
    std::cerr << "lab-source error: " << err.toString() << "\n";

  const SidecarOperatorCatalog ops( std::vector<std::string>{
    root + "/data/processing/algorithm_meta",
    root + "/data/agent/capabilities" } );

  int changed = 0;
  int unchanged = 0;
  int drifted = 0;
  for ( const auto &de : fs::directory_iterator( artifactsDir ) )
  {
    const std::string name = de.path().filename().string();
    if ( name.rfind( "lab.", 0 ) != 0 || name.size() < 10 ||
         name.substr( name.size() - 5 ) != ".json" )
      continue; // only lab.<id>.json artifacts
    const std::string labId = name.substr( 4, name.size() - 9 );

    const LabSourceEntry *entry = nullptr;
    for ( const auto &e : entries )
      if ( e.canonicalId == labId )
      {
        entry = &e;
        break;
      }
    if ( !entry )
    {
      std::cerr << "MISSING-SHIPPED-LAB: " << labId
                << " (committed artifact has no canonical source)\n";
      return 3;
    }

    const CompileResult result = compileLabToRecipe( entry->document, ops );
    if ( hasErrors( result.diagnostics ) )
    {
      std::cerr << "COMPILE-ERRORS: " << labId << "\n";
      for ( const auto &d : result.diagnostics )
        std::cerr << "  " << d.code << ": " << d.message << "\n";
      return 4;
    }

    const std::string serialized = serializeRecipe( result.recipe );
    const std::string committed = readFileBytes( de.path() );

    if ( committed == serialized )
    {
      ++unchanged;
      continue;
    }
    if ( checkOnly )
    {
      std::cout << "DRIFT " << name << " (committed " << committed.size()
                << " bytes vs fresh " << serialized.size() << " bytes)\n";
      ++drifted;
      continue;
    }

    std::ofstream out( de.path(), std::ios::binary | std::ios::trunc );
    if ( !out.good() )
    {
      std::cerr << "WRITE-FAILED: " << de.path() << "\n";
      return 5;
    }
    out << serialized;
    out.close();
    if ( !out.good() )
    {
      std::cerr << "WRITE-FAILED(close): " << de.path() << "\n";
      return 5;
    }
    ++changed;
    std::cout << "regenerated " << name << " (" << serialized.size() << " bytes)\n";
  }

  if ( checkOnly )
    std::cout << "checked " << ( unchanged + drifted ) << " artifact(s): "
              << drifted << " drifted\n";
  else
    std::cout << "done: " << changed << " regenerated, " << unchanged << " unchanged\n";
  return drifted == 0 ? 0 : 1;
}
