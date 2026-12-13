// test_app_swarm_w4_17.cpp — deterministic W4-17 regression contracts.
// Several units are private GUI wiring or worker callbacks with no narrow
// link-time seam; these tests pin the exact production contract at source
// level rather than using sleeps, network access, or modal interactions.
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QIODevice>
#include <QString>
#include <QStringList>

#include <initializer_list>

namespace
{

QString repoSource( const char *relative )
{
  QFile file( QString::fromLatin1( CMAKE_SOURCE_DIR ) + QLatin1Char( '/' )
              + QString::fromLatin1( relative ) );
  if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) )
    return {};
  return QString::fromUtf8( file.readAll() );
}

void requireSourceContract( const char *path, std::initializer_list<const char *> needles )
{
  const QString text = repoSource( path );
  REQUIRE_FALSE( text.isEmpty() );
  for ( const char *needle : needles )
  {
    CAPTURE( path, needle );
    CHECK( text.contains( QString::fromLatin1( needle ) ) );
  }
}

void rejectSourceContract( const char *path, std::initializer_list<const char *> needles )
{
  const QString text = repoSource( path );
  REQUIRE_FALSE( text.isEmpty() );
  for ( const char *needle : needles )
  {
    CAPTURE( path, needle );
    CHECK_FALSE( text.contains( QString::fromLatin1( needle ) ) );
  }
}

} // namespace

TEST_CASE( "async runner cancel marks Task Center canceled [F-S-app-dialogs-01-06]",
           "[w4-17][app][source-contract]" )
{
  requireSourceContract( "src/app/dialogs/async_algorithm_runner.cpp",
    { "markTaskCanceled(m_centerTaskId)", "m_task->cancel()" } );
}

TEST_CASE( "atmospheric dialog rejects a missing raster before dereference [F-S-app-dialogs-01-05]",
           "[w4-17][app][source-contract]" )
{
  requireSourceContract( "src/app/dialogs/atmospheric_dialog.cpp",
    { "if ( !m_rasterLayer || !m_rasterLayer->isValid() )" } );
}

TEST_CASE( "batch RS eligibility requires a single required output [F-S-app-dialogs-01-03]",
           "[w4-17][app][source-contract]" )
{
  requireSourceContract( "src/app/dialogs/batch_processing_dialog.cpp",
    { "requiredOutputParameters != 1 || !hasRequiredOutputParameter" } );
}

TEST_CASE( "batch output collision exhaustion fails closed [F-S-app-dialogs-01-04]",
           "[w4-17][app][source-contract]" )
{
  requireSourceContract( "src/app/dialogs/batch_processing_dialog.cpp",
    { "for (int suffix = 1; suffix < 10000; ++suffix)", "return QString();" } );
}

TEST_CASE( "batch immediate submission failures advance iteratively [R1-app-P3-09]",
           "[w4-17][app][source-contract]" )
{
  requireSourceContract( "src/app/dialogs/batch_processing_dialog.cpp",
    { "while (true)", "m_progressBar->setValue(m_batchIndex);" } );
}

TEST_CASE( "change detection run state does not depend on translated text [R1-app-P3-08]",
           "[w4-17][app][source-contract]" )
{
  requireSourceContract( "src/app/dialogs/change_detection_dialog.cpp",
    { "rsRunState", "QStringLiteral( \"running\" )", "QStringLiteral( \"finished\" )" } );
}

TEST_CASE( "comparison dialog has no dead preview label members [R1-app-P3-16]",
           "[w4-17][app][source-contract]" )
{
  rejectSourceContract( "src/app/dialogs/comparison_dialog.h",
    { "m_leftPreview", "m_rightPreview" } );
}

TEST_CASE( "help catalog documents current dialog method vocabularies [F-S-app-dialogs-02-03]",
           "[w4-17][app][source-contract]" )
{
  requireSourceContract( "src/app/dialogs/dialog_help_catalog.cpp",
    { "Custom Photoshop Levels", "Change Vector Analysis (CVA)", "logical operators", "sqrt/abs/pow/min/max" } );
}

TEST_CASE( "grid compatibility message prioritizes blocking issues [F-S-app-dialogs-02-08]",
           "[w4-17][app][source-contract]" )
{
  requireSourceContract( "src/app/dialogs/dialog_utils.cpp",
    { "blockingMessages", "advisoryMessages", "additional non-blocking grid warning" } );
}

TEST_CASE( "fusion dialog initializes band selectors without emitting combo signal [R1-app-P3-18]",
           "[w4-17][app][source-contract]" )
{
  requireSourceContract( "src/app/dialogs/fusion_dialog.cpp",
    { "updateMsBandSelectors( 0 )" } );
  rejectSourceContract( "src/app/dialogs/fusion_dialog.cpp",
    { "emit mMsCombo->currentIndexChanged" } );
}

TEST_CASE( "help viewer promotes H2 headings when document has no H1 [F-S-app-dialogs-02-04]",
           "[w4-17][app][source-contract]" )
{
  requireSourceContract( "src/app/dialogs/help_viewer_dialog.cpp",
    { "lastH1 ? new QTreeWidgetItem( lastH1 )", "new QTreeWidgetItem( m_tocTree )" } );
}

TEST_CASE( "image enhancement custom kernel editor is explicitly disabled [F-S-app-dialogs-02-06]",
           "[w4-17][app][source-contract]" )
{
  requireSourceContract( "src/app/dialogs/image_enhancement_panel.cpp",
    { "setEnabled( false )", "Custom Kernel (unsupported)", "not collected" } );
  rejectSourceContract( "src/app/dialogs/image_enhancement_panel.cpp",
    { "params[\"customKernel\"]" } );
}

TEST_CASE( "orthorectification CRS control documents its EPSG:4326 default [F-S-app-dialogs-02-05]",
           "[w4-17][app][source-contract]" )
{
  requireSourceContract( "src/app/dialogs/orthorectification_dialog.cpp",
    { "The default is EPSG:4326", "clear the field" } );
}

TEST_CASE( "orthorectification zero constant elevation is forwarded [F-S-app-dialogs-02-07]",
           "[w4-17][app][source-contract]" )
{
  requireSourceContract( "src/app/dialogs/orthorectification_dialog.cpp",
    { "-10001.0", "value() != m_heightSpin->minimum()" } );
  rejectSourceContract( "src/app/dialogs/orthorectification_dialog.cpp",
    { "value() != 0.0" } );
}

TEST_CASE( "processing reset copy limits the contract to the output path [F-S-app-dialogs-03-03]",
           "[w4-17][app][source-contract]" )
{
  requireSourceContract( "src/app/dialogs/raster_processing_dialog_base.cpp",
    { "Clears the output path", "parameters are left unchanged" } );
  rejectSourceContract( "src/app/dialogs/raster_processing_dialog_base.cpp",
    { "Restores all parameters" } );
}

TEST_CASE( "spectral index asset input validates without a project raster [F-S-app-dialogs-04-01]",
           "[w4-17][app][source-contract]" )
{
  requireSourceContract( "src/app/dialogs/spectral_index_dialog.cpp",
    { "bool SpectralIndexDialog::validateInputs()", "const bool assetMode", "inputRasterPath().isEmpty()" } );
}

TEST_CASE( "spectral index plain eight-band raster requires explicit band choice [F-S-app-dialogs-04-05]",
           "[w4-17][app][source-contract]" )
{
  requireSourceContract( "src/app/dialogs/spectral_index_dialog.cpp",
    { "m_requireExplicitBandSelection", "bandCount == 4 || bandCount == 7", "Select the required bands explicitly" } );
}

TEST_CASE( "display stretch uses the inspected gray band for implicit statistics [F-S-app-display-01-09]",
           "[w4-17][display][source-contract]" )
{
  requireSourceContract( "src/app/display/display_stretch_apply.cpp",
    { "inspectedGrayBand", "info.grayBand >= 1", "spec.statsBand().value_or( inspectedGrayBand )" } );
}

TEST_CASE( "network probe retries WMS capabilities with version 1.1.1 [F-S-app-display-01-08]",
           "[w4-17][display][source-contract]" )
{
  requireSourceContract( "src/app/display/network_probe.cpp",
    { "wmsVersion", "QStringLiteral( \"1.1.1\" )", "parseWmsCapabilities( legacyResponse->body )" } );
}

TEST_CASE( "piecewise enhancement filters non-finite points before sorting [R1-app-P3-25]",
           "[w4-17][display][source-contract]" )
{
  const QString text = repoSource( "src/app/display/piecewise_linear_enhancement.cpp" );
  REQUIRE_FALSE( text.isEmpty() );
  const int erase = text.indexOf( QStringLiteral( "std::remove_if" ) );
  const int sort = text.indexOf( QStringLiteral( "std::sort" ) );
  REQUIRE( erase >= 0 );
  REQUIRE( sort >= 0 );
  CHECK( erase < sort );
}
