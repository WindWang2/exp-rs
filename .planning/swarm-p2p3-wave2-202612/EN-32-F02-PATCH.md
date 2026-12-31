# EN-32-F02 — out-of-scope patch (tools/sample_foundry.cpp)

GOAL write scope does not list `tools/**` (RV-3 P1), so the fix below is NOT applied on this track.
It is preserved verbatim for the `tools/` owner: `verifyDirectory` refuses manifest entries whose `name`
is not a plain in-directory file name (traversal / absolute / drive-letter), so the verifier can no longer
hash and vouch for a file outside the directory it was asked to verify.

Reproduce the residual: forge `manifest.json` entry 0 with name `../<sibling>.tif` (or an absolute path),
record the real bytes/sha256 of that outside file and recompute `self_fingerprint` — `verifyDirectory`
returns ok and `files_checked` counts the outside file.

Disposition: `wontfix-with-reason` (write scope) — routed to the next `tools/**` track.

```diff
diff --git a/tests/test_sample_fixtures.cpp b/tests/test_sample_fixtures.cpp
index 7ec1289a65..81ee238d93 100644
--- a/tests/test_sample_fixtures.cpp
+++ b/tests/test_sample_fixtures.cpp
@@ -975,6 +975,75 @@ TEST_CASE( "verifyDirectory flags a manifest edited after generation",
            "self_fingerprint mismatch (manifest was edited after generation)" );
 }
 
+// EN-32-F02: a manifest entry must name a file INSIDE the output directory.
+// A traversal ("../x.tif") or absolute path used to be joined onto out_dir
+// (the absolute form replaces it) and the verifier then hashed — and vouched
+// for — a file outside the directory it was asked to verify, even with the
+// fingerprint recomputed over the forged manifest.
+TEST_CASE( "verifyDirectory refuses manifest entries that escape the output directory "
+           "[EN-32-F02]",
+           "[foundry][manifest]" )
+{
+    TempDir dir;
+    Options options;
+    options.out_dir = dir.str();
+    options.seed = 7;
+    GenerateResult result;
+    REQUIRE( generate( options, &result ).ok );
+
+    // The outside payload: a sibling of the output directory.
+    const fs::path outside =
+        dir.path.parent_path() / ( dir.path.filename().string() + "-outside.tif" );
+    {
+        std::ofstream out( outside, std::ios::binary );
+        out << "EN-32-F02 outside payload";
+    }
+
+    const auto forge = [&]( const std::string &entryName ) {
+        const fs::path manifest_path = dir.path / "manifest.json";
+        Json::Value root;
+        {
+            Json::CharReaderBuilder reader;
+            std::string errors;
+            std::istringstream in( readBinary( manifest_path ) );
+            REQUIRE( Json::parseFromStream( reader, in, &root, &errors ) );
+        }
+        const std::string payload = readBinary( outside );
+        root["files"][ Json::ArrayIndex( 0 )]["name"] = entryName;
+        root["files"][ Json::ArrayIndex( 0 )]["bytes"] = Json::UInt64( payload.size() );
+        root["files"][ Json::ArrayIndex( 0 )]["sha256"] =
+            sha256Hex( payload.data(), payload.size() );
+        // Recompute the self fingerprint exactly the way the generator does
+        // (ADR 0134: digest over the canonical dump without the field).
+        root.removeMember( "self_fingerprint" );
+        Json::StreamWriterBuilder writer;
+        writer["indentation"] = "  ";
+        writer["commentStyle"] = "None";
+        const std::string canonical = Json::writeString( writer, root );
+        root["self_fingerprint"] = sha256Hex( canonical.data(), canonical.size() );
+        std::ofstream out( manifest_path, std::ios::binary | std::ios::trunc );
+        out << Json::writeString( writer, root ) << '\n';
+    };
+
+    // The fingerprint itself must be consistent: without the escape guard
+    // the forged manifest would verify clean (the outside file's real
+    // bytes/sha256 are recorded).
+    for ( const std::string &name : { "../" + outside.filename().string(),
+                                      outside.string() } )
+    {
+        INFO( "entry name: " << name );
+        forge( name );
+        VerifyReport report;
+        const Outcome outcome = verifyDirectory( dir.str(), &report );
+        REQUIRE_FALSE( outcome.ok );
+        CHECK( outcome.error.category == "verify" );
+        CHECK( outcome.error.message.find( "escapes the output directory" ) != std::string::npos );
+        CHECK( report.files_checked == 0 );
+    }
+
+    fs::remove( outside );
+}
+
 TEST_CASE( "verifyDirectory detects in-place corruption and unlisted data files",
            "[foundry][manifest]" )
 {
diff --git a/tools/sample_foundry.cpp b/tools/sample_foundry.cpp
index 633e3380d8..5afd2303d9 100644
--- a/tools/sample_foundry.cpp
+++ b/tools/sample_foundry.cpp
@@ -1393,6 +1393,30 @@ Outcome generate( const Options &options, GenerateResult *result )
   return okOut();
 }
 
+namespace
+{
+
+/// True for a plain file name INSIDE one directory: non-empty, no path
+/// separators, not "." / "..", no drive-letter form (absolute on Windows).
+/// The generator only ever records such names.
+bool isPlainManifestName( const std::string &name )
+{
+  if ( name.empty() || name == "." || name == ".." )
+    return false;
+  if ( name.find_first_of( "/\\" ) != std::string::npos ||
+       name.find( '\0' ) != std::string::npos )
+    return false;
+  if ( name.size() >= 2 && name[ 1 ] == ':' )
+  {
+    const char drive = name[ 0 ];
+    if ( ( drive >= 'A' && drive <= 'Z' ) || ( drive >= 'a' && drive <= 'z' ) )
+      return false;
+  }
+  return true;
+}
+
+} // namespace
+
 Outcome verifyDirectory( const std::string &out_dir, VerifyReport *report )
 {
   if ( report )
@@ -1435,6 +1459,16 @@ Outcome verifyDirectory( const std::string &out_dir, VerifyReport *report )
       return fail( "verify", "malformed file entry in " + std::string( kManifestName ) );
     }
     const std::string name = entry["name"].asString();
+    // EN-32-F02: a manifest entry names a file INSIDE the output directory.
+    // A traversal ("../outside.tif") or an absolute path used to be joined
+    // onto out_dir (the absolute form silently replaces it) and the verifier
+    // then hashed — and vouched for — a file outside the directory it was
+    // asked to verify. Refuse the manifest outright: the generator never
+    // records a separator-bearing name (the unlisted-file scan below is
+    // non-recursive for the same reason).
+    if ( !isPlainManifestName( name ) )
+      return fail( "verify", std::string( kManifestName ) +
+                                ": file entry escapes the output directory: '" + name + "'" );
     if ( have_prev && !( prev_name < name ) )
       addProblem( "files not sorted by name near '" + name + "'" );
     if ( !listed.emplace( name, &entry ).second )
```
