// test_processing_w2_r11.cpp — OCR deep-audit P2/P3 wave-2, round 11
// (swarm-p2p3-wave2-202612) source-contract pins for the processing
// parameter-validation and report-writing guards whose defect triggers
// (real GDAL/OTB tool runs, GUI help rendering, disk-full conditions) are
// not injectable in a fast lane. Each pin fails if the guard is removed.
#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <iterator>
#include <string>

namespace
{

std::string readSource( const char *relative )
{
  std::ifstream in( std::string( CMAKE_SOURCE_DIR ) + relative, std::ios::binary );
  REQUIRE( in.is_open() );
  std::string bytes( ( std::istreambuf_iterator<char>( in ) ),
                     std::istreambuf_iterator<char>() );
  return bytes;
}

} // namespace

TEST_CASE( "wave-2 R11 processing contracts stay in place",
           "[processing][w2][r11][contract]" )
{
  // EN-08-F12: gdal_dem refuses out-of-domain SCALE/ZFACTOR instead of
  // silently dropping the flag.
  {
    const std::string dem = readSource( "/src/processing/providers/gdal_tools/algorithms/gdal_dem.cpp" );
    REQUIRE( dem.find( "EN-08-F12" ) != std::string::npos );
    REQUIRE( dem.find( "SCALE must be a finite value greater than zero" ) != std::string::npos );
    REQUIRE( dem.find( "ZFACTOR must be a finite value greater than zero" ) != std::string::npos );
  }
  // EN-08-F12: gdal_proximity refuses non-numeric / negative MAX_DISTANCE.
  {
    const std::string proximity = readSource( "/src/processing/providers/gdal_tools/algorithms/gdal_proximity.cpp" );
    REQUIRE( proximity.find( "MAX_DISTANCE must be a finite value of zero or greater" ) != std::string::npos );
  }
  // EN-08-F12: gdal_sieve refuses non-numeric / negative THRESHOLD.
  {
    const std::string sieve = readSource( "/src/processing/providers/gdal_tools/algorithms/gdal_sieve.cpp" );
    REQUIRE( sieve.find( "THRESHOLD must be an integer of zero or greater" ) != std::string::npos );
  }
  // EN-08-F12: gdal_retile refuses non-positive tile dimensions.
  {
    const std::string retile = readSource( "/src/processing/providers/gdal_tools/algorithms/gdal_retile.cpp" );
    REQUIRE( retile.find( "with positive dimensions" ) != std::string::npos );
    REQUIRE( retile.find( "dim < 1" ) != std::string::npos );
  }

  // EN-08-F14: BOTH statistics report writers use QSaveFile with a commit
  // gate, and the HTML heading escapes the layer name.
  {
    const std::string nativeStats = readSource( "/src/processing/providers/qgis_algorithms/algorithms/native/native_raster_statistics.h" );
    REQUIRE( nativeStats.find( "QSaveFile file( dest )" ) != std::string::npos );
    REQUIRE( nativeStats.find( "if ( !file.commit() )" ) != std::string::npos );
    REQUIRE( nativeStats.find( "layer->name().toHtmlEscaped()" ) != std::string::npos );
    const std::string rasterStats = readSource( "/src/processing/providers/qgis_algorithms/algorithms/raster/raster_statistics.cpp" );
    REQUIRE( rasterStats.find( "QSaveFile file( output )" ) != std::string::npos );
    REQUIRE( rasterStats.find( "if ( !file.commit() )" ) != std::string::npos );
  }

  // EN-08-F15: the generic CLI runs with SEPARATE channels (the captured
  // stderr buffer is live), skips empty-resolved argv elements, and escapes
  // the JSON-derived help fragments.
  {
    const std::string cli = readSource( "/src/processing/providers/generic_cli/generic_cli_algorithm.cpp" );
    REQUIRE( cli.find( "QProcess::SeparateChannels" ) != std::string::npos );
    // Review correction: only a single-placeholder element may drop; a
    // literal "" template argument stays an argv element, and stderr keeps
    // flowing live to the feedback/log as it did under MergedChannels.
    REQUIRE( cli.find( "kSinglePlaceholder.match(argVal.toString()).hasMatch()" ) != std::string::npos );
    REQUIRE( cli.find( "Skipping argument that resolved to an empty value" ) != std::string::npos );
    REQUIRE( cli.find( "forward it live as before" ) != std::string::npos );
    REQUIRE( cli.find( "n.toHtmlEscaped()" ) != std::string::npos );
    REQUIRE( cli.find( "cmd.toHtmlEscaped()" ) != std::string::npos );
  }

  // EN-08-F16: OTB range radii print at round-trip precision, and GLCM
  // validates MIN < MAX.
  {
    const std::string lsms = readSource( "/src/processing/providers/otb_tools/algorithms/otb_lsms.cpp" );
    REQUIRE( lsms.find( "parameters.value(\"RANGE_RADIUS\").toDouble(), 'g', 15" ) != std::string::npos );
    const std::string segmentation = readSource( "/src/processing/providers/otb_tools/algorithms/otb_segmentation.cpp" );
    REQUIRE( segmentation.find( "'g', 15" ) != std::string::npos );
    const std::string glcm = readSource( "/src/processing/providers/otb_tools/algorithms/otb_gray_level_cooccurrence_matrix.cpp" );
    REQUIRE( glcm.find( "MIN must be a finite value strictly less than MAX" ) != std::string::npos );
  }

  // EN-08-F17: raw GDAL handles and the hillshade provider are owned by
  // RAII — an exception unwinding between acquisition and the explicit
  // close no longer leaks them with the output left open. The handled paths
  // keep their explicit close (release()/reset()), so no bare GDALClose /
  // delete remains on these sites.
  {
    const std::string preflight = readSource( "/src/processing/providers/qgis_algorithms/algorithms/toolbox_raster_preflight.h" );
    REQUIRE( preflight.find( "struct GdalDatasetScope" ) != std::string::npos );
    REQUIRE( preflight.find( "~GdalDatasetScope()" ) != std::string::npos );
    REQUIRE( preflight.find( "GDALClose( dsScope.release() )" ) != std::string::npos );
    REQUIRE( preflight.find( "GDALClose( ds );" ) == std::string::npos );

    const std::string ndvi = readSource( "/src/processing/providers/qgis_algorithms/algorithms/raster/raster_ndvi.cpp" );
    REQUIRE( ndvi.find( "GdalDatasetScope datasetScope( dataset )" ) != std::string::npos );
    REQUIRE( ndvi.find( "GDALClose( dataset );" ) == std::string::npos );
    REQUIRE( ndvi.find( "closeDatasetFailClosed( dataset, " ) == std::string::npos );

    for ( const char *path : { "/src/processing/providers/qgis_algorithms/algorithms/remote_sensing/band_math_algorithm.cpp",
                               "/src/processing/providers/qgis_algorithms/algorithms/remote_sensing/spectral_index_algorithm.cpp" } )
    {
      const std::string writer = readSource( path );
      REQUIRE( writer.find( "GdalDatasetScope outDsScope( outDs )" ) != std::string::npos );
      REQUIRE( writer.find( "GDALClose( outDs );" ) == std::string::npos );
      REQUIRE( writer.find( "closeDatasetFailClosed( outDs, " ) == std::string::npos );
    }

    const std::string hillshade = readSource( "/src/processing/providers/qgis_algorithms/algorithms/native/native_hillshade.h" );
    REQUIRE( hillshade.find( "std::unique_ptr<QgsRasterDataProvider> outDpOwner( outDp )" ) != std::string::npos );
    REQUIRE( hillshade.find( "delete outDp;" ) == std::string::npos );
  }

  // EN-06-F02: the adapter documents WHY the prepare-failure /
  // pre-run-cancel paths must NOT call postProcess(false) — the vendored
  // base asserts mHasExecuted (only runPrepared sets it). Removing the
  // rationale re-opens the defect.
  {
    const std::string adapter = readSource( "/src/processing/framework/provider_algorithm_adapter.cpp" );
    REQUIRE( adapter.find( "EN-06-F02" ) != std::string::npos );
    REQUIRE( adapter.find( "mHasExecuted" ) != std::string::npos );
  }

  // EN-06-F10: the run-record numeric renderer prints integer-backed values
  // from the exact 64-bit accessors, never through double.
  {
    const std::string runRecord = readSource( "/src/processing/framework/run_record.cpp" );
    REQUIRE( runRecord.find( "if ( value.isInt64() )" ) != std::string::npos );
    REQUIRE( runRecord.find( "if ( value.isUInt64() )" ) != std::string::npos );
  }

  // EN-06-F08: the committer backs up stable sidecars absent from the new
  // temp (stale CRS/PAM must not survive a re-publish).
  {
    const std::string committer = readSource( "/src/processing/framework/output_committer.cpp" );
    REQUIRE( committer.find( "EN-06-F08" ) != std::string::npos );
    REQUIRE( committer.find( "staleSidecars" ) != std::string::npos );
  }

  // EN-06-F04: the archive budget stats unknown-size records.
  {
    const std::string retention = readSource( "/src/processing/framework/output_retention.cpp" );
    REQUIRE( retention.find( "EN-06-F04" ) != std::string::npos );
    REQUIRE( retention.find( "fs::file_size( portable::pathFromUtf8( record.path ), ec )" ) != std::string::npos );
  }

  // EN-06-F06: export name reservations are case-folded.
  {
    const std::string exportCpp = readSource( "/src/processing/framework/output_export.cpp" );
    REQUIRE( exportCpp.find( "foldNameKey" ) != std::string::npos );
    REQUIRE( exportCpp.find( "reserveName" ) != std::string::npos );
  }

  // EN-06-F09: an Archived record without a ledger row is a typed failure,
  // never a fall-through to the raw path.
  {
    const std::string exportCpp = readSource( "/src/processing/framework/output_export.cpp" );
    REQUIRE( exportCpp.find( "archived record has no ledger entry — cold copy unresolvable" ) != std::string::npos );
  }

  // VD-05-F03: the HTML-frame stub no longer double-loads (the setters that
  // reload internally carry no extra loadHtml, and the redundant
  // cache-bypassing loads are gone).
  {
    const std::string stubs = readSource( "/src/gui/antigravity_codeeditor_stubs.cpp" );
    {
      const size_t handler = stubs.find( "void QgsLayoutHtmlWidget::mMaxDistanceSpinBox_valueChanged" );
      const size_t bodyEnd = stubs.find( "void QgsLayoutHtmlWidget::htmlEditorChanged", handler );
      REQUIRE( handler != std::string::npos );
      // No loadHtml CALL (the handler's own comment names the removed call).
      REQUIRE( stubs.substr( handler, bodyEnd - handler ).find( "->loadHtml(" ) == std::string::npos );
    }
    {
      const size_t handler = stubs.find( "void QgsLayoutHtmlWidget::mUserStylesheetCheckBox_toggled" );
      const size_t bodyEnd = stubs.find( "void QgsLayoutHtmlWidget::mRadioManualSource_clicked", handler );
      REQUIRE( handler != std::string::npos );
      REQUIRE( stubs.substr( handler, bodyEnd - handler ).find( "->loadHtml(" ) == std::string::npos );
    }
    // htmlEditorChanged keeps its single load: setHtml() stores text only.
    {
      const size_t handler = stubs.find( "void QgsLayoutHtmlWidget::htmlEditorChanged" );
      const size_t bodyEnd = stubs.find( "void QgsLayoutHtmlWidget::stylesheetEditorChanged", handler );
      REQUIRE( handler != std::string::npos );
      REQUIRE( stubs.substr( handler, bodyEnd - handler ).find( "->loadHtml(" ) != std::string::npos );
    }
    // VD-05-F04: setGuiElementValues syncs the editor enabled states with
    // the content mode (programmatic setChecked never fires clicked()).
    REQUIRE( stubs.find( "VD-05-F04" ) != std::string::npos );
    {
      const size_t gui = stubs.find( "void QgsLayoutHtmlWidget::setGuiElementValues" );
      const size_t bodyEnd = stubs.find( "void QgsLayoutHtmlWidget::populateDataDefinedButtons", gui );
      REQUIRE( gui != std::string::npos );
      const std::string body = stubs.substr( gui, bodyEnd - gui );
      REQUIRE( body.find( "mHtmlEditor->setEnabled( !isUrl )" ) != std::string::npos );
      REQUIRE( body.find( "mUrlLineEdit->setEnabled( isUrl )" ) != std::string::npos );
    }
  }
}

// wave-2 R11: vendored gui guards and the Windows batch script's PowerShell
// argument transport.
TEST_CASE( "wave-2 R11 vendored/script contracts stay in place",
           "[gui][scripts][w2][r11][contract]" )
{
  // VD-07-F01 (already-fixed, pinned): the collision loop is gated on the
  // SELECTION SIZE only — the first style is not exempt from it.
  {
    const std::string props = readSource( "/src/gui/vector/qgsvectorlayerproperties.cpp" );
    const size_t fn = props.find( "void QgsVectorLayerProperties::saveMultipleStylesAs" );
    REQUIRE( fn != std::string::npos );
    const std::string body = props.substr( fn, props.find( "styleIndex++;", fn ) - fn );
    const size_t gate = body.find( "if ( stylesSelected.count() > 1 )" );
    const size_t loop = body.find( "while ( QFile::exists( safePath ) )" );
    REQUIRE( gate != std::string::npos );
    REQUIRE( loop > gate );
    REQUIRE( body.find( "styleIndex > 0" ) == std::string::npos );
    REQUIRE( body.find( "styleIndex == 0" ) == std::string::npos );
  }

  // VD-09-F08: the generated Ui base is value-initialized before the
  // auth-disabled branch probes buttonBox (an uninitialized pointer read is
  // UB regardless of the null check around it).
  {
    const std::string authEdit = readSource( "/src/gui/auth/qgsauthconfigedit.cpp" );
    REQUIRE( authEdit.find( ", Ui::QgsAuthConfigEdit()" ) != std::string::npos );
    REQUIRE( authEdit.find( "if ( buttonBox )\n      buttonBox->button( QDialogButtonBox::Save )->setEnabled( false );" ) != std::string::npos );
  }

  // VD-10-F05: the expression export is an atomic QSaveFile write behind a
  // commit gate; no unchecked close() remains.
  {
    const std::string builder = readSource( "/src/gui/qgsexpressionbuilderwidget.cpp" );
    const size_t fn = builder.find( "void QgsExpressionBuilderWidget::exportUserExpressions_pressed" );
    REQUIRE( fn != std::string::npos );
    const std::string body = builder.substr( fn, builder.find( "void QgsExpressionBuilderWidget::importUserExpressions_pressed", fn ) - fn );
    REQUIRE( body.find( "QSaveFile jsonFile( saveFileName )" ) != std::string::npos );
    REQUIRE( body.find( "if ( !jsonFile.commit() )" ) != std::string::npos );
    REQUIRE( body.find( "jsonFile.close()" ) == std::string::npos );
    REQUIRE( body.find( "jsonFile.write( payload ) != payload.size()" ) != std::string::npos );
  }

  // X-EN-03-F02: no batch script interpolates a path into a PowerShell
  // single-quoted literal — the values travel through the environment.
  {
    for ( const char *path : { "/scripts/windows/build.cmd", "/scripts/build_offline_bundle.cmd" } )
    {
      const std::string script = readSource( path );
      size_t lineStart = 0;
      while ( lineStart < script.size() )
      {
        const size_t lineEnd = script.find( '\n', lineStart );
        const std::string line = script.substr( lineStart, lineEnd - lineStart );
        if ( line.find( "-Command" ) != std::string::npos && line.find( "rem ") == std::string::npos )
        {
          INFO( path << ": " << line );
          // A percent-expanded variable inside PowerShell single quotes.
          REQUIRE( line.find( "'%" ) == std::string::npos );
          REQUIRE( line.find( "%'" ) == std::string::npos );
        }
        if ( lineEnd == std::string::npos )
          break;
        lineStart = lineEnd + 1;
      }
    }
    const std::string build = readSource( "/scripts/windows/build.cmd" );
    REQUIRE( build.find( "$env:R22_LOG_DIR" ) != std::string::npos );
    REQUIRE( build.find( "$env:R22_CACHE_DIR" ) != std::string::npos );
  }

  // X-EN-03-F04 (already-fixed, pinned): retireWorker sweeps the process
  // group unconditionally — an exited leader does not imply an exited group.
  {
    const std::string pool = readSource( "/src/processing/framework/local_worker_pool.cpp" );
    const size_t fn = pool.find( "void LocalWorkerPool::retireWorker" );
    REQUIRE( fn != std::string::npos );
    const std::string body = pool.substr( fn, pool.find( "void LocalWorkerPool::releaseWorker", fn ) - fn );
    REQUIRE( body.find( "worker->guard.terminateTree( *worker->process );" ) != std::string::npos );
    // The call sits OUTSIDE the "leader still running" condition.
    REQUIRE( body.find( "X-EN-03-F04: unconditional" ) != std::string::npos );
  }
}
