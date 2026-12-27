// tests/test_pi_p5_probe_schema.cpp
// The P5 release probe ships in two host-native forms: scripts/
// pi_p5_release_probe.sh (Linux) and scripts/pi_p5_release_probe.ps1
// (Windows). The acceptance GOAL pins ONE report contract across both:
// schema sicnu.pi-p5-report/1, an identical top-level field set (including
// the four acceptance-row verdicts), identical successful lifecycle payload
// field sets, the same lifecycle step names and the same exit-code semantics
// (0 all passed / 1 probe infrastructure error / 2 acceptance item failed or
// partial with a complete report / 3 host unsupported).
// This source-contract test locks that agreement statically so neither form
// can drift alone; it reads the two scripts as text and links no production
// library.
#include <QMap>
#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>

#include <catch2/catch_test_macros.hpp>

namespace {

QString readScript( const QString &path )
{
  QFile file( path );
  REQUIRE( file.open( QIODevice::ReadOnly | QIODevice::Text ) );
  return QString::fromUtf8( file.readAll() );
}

// PowerShell form: every report key is a line inside the New-Report function
// shaped like `      name          = value`; the function ends at a
// column-zero closing brace.
QSet<QString> ps1ReportFields( const QString &text )
{
  const int start = text.indexOf( QLatin1String( "function New-Report {" ) );
  REQUIRE( start >= 0 );
  const QRegularExpression closingBrace( QStringLiteral( "^\\}" ),
                                         QRegularExpression::MultilineOption );
  const int end = text.indexOf( closingBrace, start );
  REQUIRE( end > start );
  QSet<QString> fields;
  const QRegularExpression keyPattern( QStringLiteral( "^\\s+([a-z_]+)\\s+=\\s" ),
                                       QRegularExpression::MultilineOption );
  auto it = keyPattern.globalMatch( text.mid( start, end - start ) );
  while ( it.hasNext() )
    fields.insert( it.next().captured( 1 ) );
  return fields;
}

// Shell form: the report is written from an explicit here-document template in
// which every key (top level and the acceptance_rows block) sits on its own
// line as `"key": value`.
QSet<QString> shReportFields( const QString &text )
{
  // TE-10-F06: scope to the report here-document body ONLY — scanning the
  // whole script picked up "key": lines from other JSON fragments.
  const int start = text.indexOf( QLatin1String( "cat > \"$OUT_DIR/probe-report.json\" <<EOF" ) );
  REQUIRE( start >= 0 ); // here-doc anchor must exist
  const int end = text.indexOf( QLatin1String( "\nEOF\n" ), start );
  REQUIRE( end > start );
  QSet<QString> fields;
  const QRegularExpression keyPattern( QStringLiteral( "^\\s*\"([a-z_]+)\":" ),
                                       QRegularExpression::MultilineOption );
  auto it = keyPattern.globalMatch( text.mid( start, end - start ) );
  while ( it.hasNext() )
    fields.insert( it.next().captured( 1 ) );
  return fields;
}

// Successful lifecycle payloads must agree too, not only the top-level report
// keys. The shell form stores each success payload in STEP_<NAME>="..."; the
// PowerShell form uses Set-Step $Report '<name>' @{ ... }.
QSet<QString> shStepFields( const QString &text, const QString &step )
{
  const QString prefix = QStringLiteral( "STEP_%1=\"" ).arg( step.toUpper() );
  const QRegularExpression assignment( QRegularExpression::escape( prefix ) + "([^\\n]*)\"" );
  QString captured;
  auto assignments = assignment.globalMatch( text );
  while ( assignments.hasNext() )
    captured = assignments.next().captured( 1 );
  if ( captured.isEmpty() )
    return {};
  QSet<QString> fields;
  const QRegularExpression keyPattern( QStringLiteral( "\\\\\"([a-z0-9_]+)\\\\\":" ) );
  auto it = keyPattern.globalMatch( captured );
  while ( it.hasNext() )
    fields.insert( it.next().captured( 1 ) );
  return fields;
}

QSet<QString> ps1StepFields( const QString &text, const QString &step )
{
  const QString anchor = QStringLiteral( "Set-Step $Report '%1' @{" ).arg( step );
  const QRegularExpression assignment( QRegularExpression::escape( anchor ) + "([\\s\\S]*?)\\}" );
  const auto match = assignment.match( text );
  REQUIRE( match.hasMatch() ); // TE-10-F06: ps1 step anchor missing must fail loudly
  QSet<QString> fields;
  const QRegularExpression keyPattern( QStringLiteral( "([a-z0-9_]+)\\s*=" ) );
  auto it = keyPattern.globalMatch( match.captured( 1 ) );
  while ( it.hasNext() )
    fields.insert( it.next().captured( 1 ) );
  return fields;
}

} // namespace

TEST_CASE( "P5 probe report schema is shared across the Linux and Windows probe forms",
           "[buildci][probe][schema]" )
{
  const QString shPath = QStringLiteral( CMAKE_SOURCE_DIR )
                         + QStringLiteral( "/scripts/pi_p5_release_probe.sh" );
  const QString ps1Path = QStringLiteral( CMAKE_SOURCE_DIR )
                          + QStringLiteral( "/scripts/pi_p5_release_probe.ps1" );
  INFO( shPath.toStdString() );
  INFO( ps1Path.toStdString() );
  const QString sh = readScript( shPath );
  const QString ps1 = readScript( ps1Path );

  SECTION( "both forms declare the shared schema name" )
  {
    REQUIRE( sh.contains( QLatin1String( "sicnu.pi-p5-report/1" ) ) );
    REQUIRE( ps1.contains( QLatin1String( "sicnu.pi-p5-report/1" ) ) );
  }

  SECTION( "report field sets are identical and complete" )
  {
    const QSet<QString> shFields = shReportFields( sh );
    const QSet<QString> ps1Fields = ps1ReportFields( ps1 );
    INFO( "shell fields:" + QStringList( shFields.values() ).join( QStringLiteral( "," ) ).toStdString() );
    INFO( "powershell fields:" + QStringList( ps1Fields.values() ).join( QStringLiteral( "," ) ).toStdString() );
    REQUIRE( shFields == ps1Fields );
    const QStringList required = {
      QStringLiteral( "schema" ), QStringLiteral( "generated_utc" ),
      QStringLiteral( "platform" ), QStringLiteral( "tool_version" ),
      QStringLiteral( "status" ), QStringLiteral( "executed" ),
      QStringLiteral( "reason" ), QStringLiteral( "language" ),
      QStringLiteral( "steps" ), QStringLiteral( "path_isolated" ),
      QStringLiteral( "system_node_found" ), QStringLiteral( "system_npm_found" ),
      QStringLiteral( "system_python_found" ), QStringLiteral( "screenshots" ),
      QStringLiteral( "acceptance_rows" ), QStringLiteral( "sdk_model_compatible" ),
      QStringLiteral( "offline_relocation" ), QStringLiteral( "result_ui" ),
      QStringLiteral( "bilingual" ) };
    for ( const QString &field : required )
    {
      INFO( field.toStdString() );
      REQUIRE( shFields.contains( field ) );
      REQUIRE( ps1Fields.contains( field ) );
    }
  }

  SECTION( "lifecycle step names match" )
  {
    for ( const char *step : { "build", "staging", "relocation", "isolation",
                               "cold_start", "delivery", "visible_rows", "error" } )
    {
      const QString name = QString::fromLatin1( step );
      INFO( name.toStdString() );
      REQUIRE( sh.contains( name ) );
      REQUIRE( ps1.contains( name ) );
    }
  }

  SECTION( "lifecycle payload field sets match" )
  {
    for ( const char *step : { "build", "staging", "relocation", "isolation",
                               "cold_start", "delivery", "visible_rows", "error" } )
    {
      const QString name = QString::fromLatin1( step );
      const QSet<QString> shFields = shStepFields( sh, name );
      const QSet<QString> ps1Fields = ps1StepFields( ps1, name );
      INFO( name.toStdString() );
      INFO( "shell payload fields:" + QStringList( shFields.values() ).join( QStringLiteral( "," ) ).toStdString() );
      INFO( "powershell payload fields:" + QStringList( ps1Fields.values() ).join( QStringLiteral( "," ) ).toStdString() );
      REQUIRE_FALSE( shFields.isEmpty() );
      static const QMap<QString, QStringList> requiredKeys = {
        { QStringLiteral( "build" ), { "build_dir", "exit_code", "mode", "budget_minutes",
                                        "budget_base_minutes", "budget_extension_minutes",
                                        "host_load1", "host_cpu_count", "host_mem_available_mb" } },
        { QStringLiteral( "staging" ), { "exit_code", "sha256_sidecar", "zip", "zip_bytes" } },
        { QStringLiteral( "relocation" ), { "exit_code", "path", "space_and_cjk" } },
        { QStringLiteral( "isolation" ), { "child_path", "exit_code", "system_node_found", "system_npm_found", "system_python_found" } },
        { QStringLiteral( "cold_start" ), { "exe", "exit_code", "seconds" } },
        { QStringLiteral( "delivery" ), { "exit_code", "harness", "packaged_python", "pi_prefix" } },
        { QStringLiteral( "visible_rows" ), { "exit_code", "harness", "languages", "evidence_dir" } },
        { QStringLiteral( "error" ), { "exit_code", "message" } },
      };
      // TE-10-F06: shFields == ps1Fields alone passes if BOTH sides drop a
      // lifecycle field together — assert canonical keys on each side too.
      for ( const QString &key : requiredKeys.value( name ) )
      {
        INFO( name.toStdString() + " missing key " + key.toStdString() );
        CHECK( shFields.contains( key ) );
        CHECK( ps1Fields.contains( key ) );
      }
      REQUIRE( shFields == ps1Fields );
    }
  }

  SECTION( "partial acceptance rows force the acceptance-failure exit" )
  {
    REQUIRE( sh.contains( QLatin1String( "partial*" ) ) );
    REQUIRE( ps1.contains( QLatin1String( "StartsWith('partial')" ) ) );
  }

  // pi-sdk-1-12-and-acceptance-closure-202612: the "结果界面 / 双语" rows are
  // closed out by the visible-rows harness — the result-card show-on-map
  // click, a cross-process exit/reopen, the localized failure dialog and the
  // localized Python task titles. Both probe forms must run it per language
  // with REQUIRE semantics and fail closed on its exact screenshot inventory;
  // a form that drops the step alone must fail this contract.
  SECTION( "visible-row close-out invariants are locked in both forms" )
  {
    for ( const QString &text : { sh, ps1 } )
    {
      const std::string formLabel = ( text == sh ) ? "shell form" : "powershell form";
      INFO( formLabel );
      REQUIRE( text.contains( QLatin1String( "test_pi_p5_visible_rows" ) ) );
      REQUIRE( text.contains( QLatin1String( "Visible P5 rows deliver*" ) ) );
      REQUIRE( text.contains( QLatin1String( "SICNU_PI_P5_VISIBLE_PHASE" ) ) );
      REQUIRE( text.contains( QLatin1String( "SICNU_PI_P5_VISIBLE_REQUIRE" ) ) );
      REQUIRE( text.contains( QLatin1String( "visible rows did not produce the exact screenshot inventory" ) ) );
      for ( const char *shot : { "job-titles", "show-on-map", "error-dialog", "reopened" } )
        REQUIRE( text.contains( QString::fromLatin1( shot ) ) );
      // The reopen leg must run as its own process (application-level
      // exit/reopen), not an in-process restore. Anchors are per form: the
      // shell form exports the phase inline; the PowerShell form assigns it
      // per loop phase.
      if ( text == sh )
      {
        const int deliverPos = sh.indexOf( QLatin1String( "SICNU_PI_P5_VISIBLE_PHASE=deliver" ) );
        const int reopenPos = sh.indexOf( QLatin1String( "SICNU_PI_P5_VISIBLE_PHASE=reopen" ) );
        REQUIRE( deliverPos >= 0 );
        REQUIRE( reopenPos > deliverPos );
      }
      else
      {
        REQUIRE( ps1.contains( QLatin1String( "$visibleEnv['SICNU_PI_P5_VISIBLE_PHASE'] = $phase" ) ) );
        REQUIRE( ps1.contains( QLatin1String( "@('deliver', 'reopen')" ) ) );
      }
      // The result row must no longer be partial "because the step is
      // missing": a passing run states passed, a failing one failed.
      REQUIRE( text.contains( QLatin1String( "show-on-map click loads the main canvas" ) ) );
      REQUIRE( !text.contains( QLatin1String( "show-on-map click is not covered by this harness" ) ) );
      // O4 parity: the four-way Pi combo is REQUIRED to run in both forms — a
      // missing prefix must fail the delivery, never skip the combo.
      if ( text == sh )
        REQUIRE( sh.contains( QLatin1String( "\"SICNU_TEST_REQUIRE_PI=1\"" ) ) );
      else
        REQUIRE( ps1.contains( QLatin1String( "$driverEnv['SICNU_TEST_REQUIRE_PI'] = '1'" ) ) );
    }
    // Evidence-policy invariants of the shell form: the report and the build
    // / stage logs carry no user-directory paths, and the four-way mask
    // covers the whole model combobox (a zh_CN layout had leaked the first
    // letters of the fixture model name).
    REQUIRE( sh.contains( QLatin1String( "<repo>" ) ) );
    REQUIRE( sh.contains( QLatin1String( "| deidentify >" ) ) );
    REQUIRE( sh.contains( QLatin1String( "whole model-combobox interior is masked" ) ) );
    REQUIRE( ps1.contains( QLatin1String( "build_dir = $buildDirReport" ) ) );
    // Report path fields are evidence too: ZIP, screenshot and visible
    // evidence-dir values must pass through the same deidentification rule.
    REQUIRE( sh.contains( QLatin1String( "ZIP_REPORT" ) ) );
    REQUIRE( sh.contains( QLatin1String( "VISIBLE_EVIDENCE_REPORT" ) ) );
    REQUIRE( sh.contains( QLatin1String( "report_path(path)" ) ) );
    REQUIRE( ps1.contains( QLatin1String( "ConvertTo-ReportPath $zipPath $repoRoot" ) ) );
    REQUIRE( ps1.contains( QLatin1String( "ConvertTo-ReportPath (Join-Path $visibleOut $_) $repoRoot" ) ) );
    REQUIRE( ps1.contains( QLatin1String( "evidence_dir = (ConvertTo-ReportPath $visibleOut $repoRoot)" ) ) );
  }

  SECTION( "release-build budget is host-adaptive, bounded and reported in both forms" )
  {
    for ( const QString &text : { sh, ps1 } )
    {
      for ( const char *field : { "budget_minutes", "budget_base_minutes", "budget_extension_minutes",
                                  "host_load1", "host_cpu_count", "host_mem_available_mb" } )
      {
        INFO( field );
        REQUIRE( text.contains( QString::fromLatin1( field ) ) );
      }
      // The base and hard cap are the acceptance contract; neither form may
      // extend the budget indefinitely or silently keep the fixed 90-minute guard.
      REQUIRE( text.contains( QLatin1String( "90" ) ) );
      REQUIRE( text.contains( QLatin1String( "150" ) ) );
      REQUIRE( !text.contains( QLatin1String( "Assert-Budget $buildStarted 90" ) ) );
      REQUIRE( !text.contains( QLatin1String( "budget_exceeded \"$BUILD_STARTED\" 90" ) ) );
    }
    REQUIRE( sh.contains( QLatin1String( "compute_build_budget" ) ) );
    REQUIRE( ps1.contains( QLatin1String( "Get-BuildBudget" ) ) );
    // The cap is enforced while the build is running; a post-hoc elapsed-time
    // message alone cannot satisfy the acceptance timeout contract.
    REQUIRE( sh.contains( QLatin1String( "os.killpg" ) ) );
    REQUIRE( sh.contains( QLatin1String( "sys.exit(124 if timed_out.is_set() else return_code)" ) ) );
    REQUIRE( ps1.contains( QLatin1String( "Invoke-BudgetedBuild" ) ) );
    REQUIRE( ps1.contains( QLatin1String( "taskkill.exe /PID" ) ) );
  }

  SECTION( "exit-code semantics are documented identically in both forms" )
  {
    const QString semantics = QStringLiteral(
      "0 all acceptance rows passed" );
    REQUIRE( sh.contains( semantics ) );
    REQUIRE( ps1.contains( semantics ) );
    // The shell form also carries literal exit statuses for 0/2/3.
    REQUIRE( sh.contains( QLatin1String( "exit 3" ) ) );
    REQUIRE( sh.contains( QLatin1String( "exit 2" ) ) );
    REQUIRE( sh.contains( QLatin1String( "exit 0" ) ) );
    // The PowerShell form carries exit 3 literally and selects 2/0 by verdict.
    REQUIRE( ps1.contains( QLatin1String( "exit 3" ) ) );
    REQUIRE( ps1.contains( QLatin1String( "$(if ($failed) { 2 } else { 0 })" ) ) );
  }

  // The Windows-form fail-closed fixes from the empty-pass review (O1/O2/O3/O4)
  // are locked here too: the -SelfTest entry only runs where pwsh exists, so a
  // non-Windows host otherwise has no guard against these defects returning.
  SECTION( "windows form fail-closed invariants are locked" )
  {
    // O2: the delivery filter is the single-sourced comma-free wildcard prefix
    // (a comma-containing Catch2 name parses as several filters, "No tests ran").
    REQUIRE( ps1.contains( QLatin1String( "$script:DeliveryHarnessFilter = 'Approved Python GUI calls deliver*'" ) ) );
    REQUIRE( !QRegularExpression( QStringLiteral( "-ArgumentList\\s+'Approved[^']*'" ) ).match( ps1 ).hasMatch() );
    // O1: the managed-env root is prepared via the prepare harness before the
    // four-way delivery starts.
    REQUIRE( ps1.contains( QLatin1String( "test_python_agent_mvp.exe" ) ) );
    const int preparePos = ps1.indexOf( QLatin1String( "Python agent prepares an environment and delivers a verified NDVI change mask" ) );
    const int deliveryPos = ps1.indexOf( QLatin1String( "Start-Process -FilePath $harnessExe" ) );
    REQUIRE( preparePos >= 0 );
    REQUIRE( deliveryPos > preparePos );
    // O4: Pi combos are required and the exact four-way inventory fails closed.
    REQUIRE( ps1.contains( QLatin1String( "$driverEnv['SICNU_TEST_REQUIRE_PI'] = '1'" ) ) );
    REQUIRE( ps1.contains( QLatin1String( "$script:RequiredScreenshotNames" ) ) );
    for ( const char *image : { "fourway-en-native.png", "fourway-en-pi.png",
                                "fourway-zh_CN-native.png", "fourway-zh_CN-pi.png" } )
      REQUIRE( ps1.contains( QString::fromLatin1( image ) ) );
    REQUIRE( ps1.contains( QLatin1String( "did not produce the exact four-way screenshot inventory" ) ) );
    // O3: the report platform is host-derived, never a hardcoded literal.
    REQUIRE( ps1.contains( QLatin1String( "function Get-HostPlatform" ) ) );
    REQUIRE( ps1.contains( QLatin1String( "platform        = Get-HostPlatform" ) ) );
    REQUIRE( !ps1.contains( QLatin1String( "platform        = 'windows'" ) ) );
    // The -SelfTest entry exercises these invariants where pwsh exists.
    REQUIRE( ps1.contains( QLatin1String( "[switch]$SelfTest" ) ) );
  }
}
