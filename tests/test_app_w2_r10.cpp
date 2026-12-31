// test_app_w2_r10.cpp — OCR deep-audit P2/P3 wave-2, round 10
// (swarm-p2p3-wave2-202612) source-contract pins: agent/app/core guards
// whose defect triggers (UI lifecycle races, vendored label-engine edge
// cases, exit-time thread waits) are not injectable in a fast lane. Each
// pin fails if the guard is removed.
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QString>

TEST_CASE( "wave-2 R10 source contracts: agent/app/core guards stay in place",
           "[app][w2][r10][contract]" )
{
  auto readSource = []( const char *relative ) {
    QFile file( QString( CMAKE_SOURCE_DIR ) + QString::fromUtf8( relative ) );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    return QString::fromUtf8( file.readAll() );
  };

  // AG3-02-F12: modality facets match ANY-of (the schema documents the
  // contract), never all-of.
  const QString catalog = readSource( "/src/agent/tool_catalog/agent_tool_catalog.cpp" );
  REQUIRE( catalog.contains( QStringLiteral( "AG3-02-F12: modalities is an ANY-of facet list" ) ) );
  REQUIRE( catalog.contains( QStringLiteral( "if ( !anyMatched )" ) ) );

  // UI3-02-F15: the crash live payload shrinks by entries and, in the
  // limit, emits a minimal valid fragment with a truncation marker — no
  // raw byte clamp at the builder OR the publish seam. (Behaviour is covered
  // in test_crash_record.)
  const QString crashRecord = readSource( "/src/app/session/crash_record.cpp" );
  REQUIRE( !crashRecord.contains( QStringLiteral( "bytes.resize( kLivePayloadBytes - 1 )" ) ) );
  REQUIRE( !crashRecord.contains( QStringLiteral( "kLivePayloadBytes - 1 ] = '\\0'" ) ) );
  REQUIRE( crashRecord.contains( QStringLiteral( R"(\"notifications\":[],\"tasks\":[],\"truncated\":true)" ) ) );
  REQUIRE( crashRecord.contains( QStringLiteral( R"(,\"truncated\":true)" ) ) );

  // UI3-03-F03: swipe layer bindings are re-applied on every enable.
  const QString georef = readSource( "/src/app/workbench/georef_dual_window.cpp" );
  const qsizetype enableBranch =
    georef.indexOf( QStringLiteral( "UI3-03-F03: the layer bindings are re-applied" ) );
  const qsizetype setBase =
    georef.indexOf( QStringLiteral( "->setBaseLayer(mSourceLayer)" ), enableBranch );
  REQUIRE( enableBranch >= 0 );
  REQUIRE( setBase > enableBranch );
  // The binding block is gated on EVERY enable, not on first creation.
  REQUIRE( georef.contains( QStringLiteral( "if (enabled) {\n        if (!mSwipeTool)" ) ) );
  REQUIRE( !georef.contains( QStringLiteral( "if (enabled && !mSwipeTool)" ) ) );

  // UI3-03-F05: the profile step count is clamped in the DOUBLE domain
  // before the int conversion (a > INT_MAX-pixel transect used to make the
  // float→int conversion undefined) and non-finite lengths fold to the
  // minimum.
  {
    const QString crossSection = readSource( "/src/app/widgets/cross_section_widget.cpp" );
    REQUIRE( crossSection.contains( QStringLiteral( "UI3-03-F05" ) ) );
    REQUIRE( crossSection.contains( QStringLiteral( "std::clamp(std::ceil(length), 2.0," ) ) );
    REQUIRE( crossSection.contains( QStringLiteral( "std::isfinite(length)" ) ) );
    REQUIRE( !crossSection.contains( QStringLiteral( "static_cast<int>(std::ceil(length))" ) ) );
  }

  // UI3-02-F16: a failed sidecar clear after a successful save is surfaced —
  // a stale autosave copy would otherwise be re-offered as "recovery" at the
  // next start. (The dialog's Discard path is covered behaviourally in
  // test_recovery_dialog.)
  {
    const QString mainWindow = readSource( "/src/app/main_window.cpp" );
    const qsizetype clearFn =
      mainWindow.indexOf( QStringLiteral( "void QgisDesktopWindow::clearAutosaveSidecar" ) );
    const qsizetype clearEnd =
      mainWindow.indexOf( QStringLiteral( "void QgisDesktopWindow::notifyAutosaveIssue" ), clearFn );
    REQUIRE( clearFn >= 0 );
    REQUIRE( clearEnd > clearFn );
    const QString body = mainWindow.mid( clearFn, clearEnd - clearFn );
    REQUIRE( body.contains( QStringLiteral(
               "if ( !sicnu::app::session::AutosaveStore::clearSidecar( projectPath.toStdString() ) )" ) ) );
    REQUIRE( body.contains( QStringLiteral( "notifyAutosaveIssue(" ) ) );
  }

  // VD-01-F01: an empty geometry produces no label candidates (no x[0]
  // out-of-bounds read).
  const QString palFeature = readSource( "/src/core/pal/feature.cpp" );
  {
    const qsizetype guard = palFeature.indexOf( QStringLiteral( "VD-01-F01: an empty GEOS_POINT" ) );
    const qsizetype use = palFeature.indexOf( QStringLiteral( "createCandidatesOverPoint( x[0]" ) );
    REQUIRE( guard >= 0 );
    REQUIRE( use > guard );
  }

  // VD-01-F02 (already-fixed, pinned): the collinear hull guard precedes
  // the convexHull[2] access.
  {
    const QString palGeom = readSource( "/src/core/pal/geomfunction.cpp" );
    const qsizetype guard = palGeom.indexOf( QStringLiteral( "if ( convexHull.size() < 3 )" ) );
    const qsizetype access = palGeom.indexOf( QStringLiteral( "pts[convexHull[2]]" ) );
    REQUIRE( guard >= 0 );
    REQUIRE( access > guard );
  }

  // VD-02-F02 (already-fixed, pinned): the derived-CRS enum case is
  // version-guarded for PROJ < 9.2.
  const QString crs = readSource( "/src/core/proj/qgscoordinatereferencesystem.cpp" );
  REQUIRE( crs.contains(
             QStringLiteral(
               "#if PROJ_VERSION_MAJOR > 9 || ( PROJ_VERSION_MAJOR == 9 && PROJ_VERSION_MINOR >= 2 )\n    case PJ_TYPE_DERIVED_PROJECTED_CRS:" ) ) );

  // VD-02-F03 (already-fixed, pinned): a failed PROJ code query SKIPS the
  // authority sync instead of flattening to an empty (data-destroying)
  // list.
  REQUIRE( crs.contains( QStringLiteral( "codesQueryFailed" ) ) );

  // VD-04-F01 (pinned): BOTH reset() overloads carry the self-assignment
  // guard.
  const QString uniquePtr = readSource( "/src/core/qobjectuniqueptr.h" );
  REQUIRE( uniquePtr.contains( QStringLiteral(
             "if ( p == mPtr.data() )" ) ) );
  REQUIRE( uniquePtr.contains( QStringLiteral(
             "if ( p == mChild )" ) ) );

  // VD-09-F04 (already-fixed, pinned): a null fill symbol breaks the shape
  // background render.
  const QString textRenderer = readSource( "/src/core/textrenderer/qgstextrenderer.cpp" );
  REQUIRE( textRenderer.contains(
             QStringLiteral( "if ( !renderedSymbol )\n        break;" ) ) );

  // VD-09-F07 (already-fixed, pinned): the sprite resolution is RFC 3986
  // url.resolved against the style URL.
  const QString vtUtils = readSource( "/src/core/vectortile/qgsvectortileutils.cpp" );
  REQUIRE( vtUtils.contains( QStringLiteral( "url.resolved( sprite" ) ) );
}

// ---------------------------------------------------------------------------
// R13 source contracts — the items that were deferred behind #3002 and came
// back into scope once it merged. Each pin fails if the guard is removed.
// ---------------------------------------------------------------------------

TEST_CASE( "wave-2 R13 source contracts: agent/app guards stay in place",
           "[app][w2][r13][contract]" )
{
  auto readSource = []( const char *relative ) {
    QFile file( QString( CMAKE_SOURCE_DIR ) + QString::fromUtf8( relative ) );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    return QString::fromUtf8( file.readAll() );
  };

  // AG3-02-F06: raster/vector inspect execute on a worker (QtConcurrent)
  // and complete on the keeper thread; the outputs tools stay synchronous.
  // p2p3-inline-a folded the inline id check into heavySpatialTool() (same
  // two ids) and added worker-side exception conversion plus a named watcher
  // the destructor drains — the routing contract itself is unchanged.
  const QString toolHost = readSource( "/src/agent/runtime/agent_tool_host.cpp" );
  const qsizetype heavySet = toolHost.indexOf(
    QStringLiteral( "bool heavySpatialTool( const QString &id )" ) );
  REQUIRE( heavySet >= 0 );
  const qsizetype heavySetEnd = toolHost.indexOf( QStringLiteral( "return ids.contains( id );" ), heavySet );
  REQUIRE( heavySetEnd > heavySet );
  const QString heavyBody = toolHost.mid( heavySet, heavySetEnd - heavySet );
  REQUIRE( heavyBody.contains( QStringLiteral( "spatial:raster_inspect" ) ) );
  REQUIRE( heavyBody.contains( QStringLiteral( "spatial:vector_inspect" ) ) );
  REQUIRE( !heavyBody.contains( QStringLiteral( "asset:export" ) ) );
  const qsizetype inspectGate = toolHost.indexOf( QStringLiteral( "if ( heavySpatialTool( id ) )" ) );
  REQUIRE( inspectGate > heavySetEnd );
  const qsizetype asyncRun = toolHost.indexOf(
    QStringLiteral( "watcher->setFuture( QtConcurrent::run( [spatialTool = *spatial, args]() -> HeavyOutcome {" ),
    inspectGate );
  REQUIRE( asyncRun > inspectGate );
  REQUIRE( asyncRun < toolHost.indexOf( QStringLiteral( "spatialToolResult( ( *spatial )->execute( args ) )" ), inspectGate ) );

  // UI3-02-F09: a malformed uncertainty sidecar is surfaced, not swallowed.
  const QString obiaWindow = readSource( "/src/app/obia/rs_obia_main_window.cpp" );
  REQUIRE( obiaWindow.contains( QStringLiteral( "Uncertainty sidecar ignored (%1)" ) ) );
  REQUIRE( !obiaWindow.contains( QStringLiteral( "uncertainties, segmentClasses );\n            }\n            else") ) );

  // UI3-02-F12: a sidecar written without the data catalog is reported.
  const QString mainWindow = readSource( "/src/app/main_window.cpp" );
  REQUIRE( mainWindow.contains( QStringLiteral( "bool catalogEmbedded = true;" ) ) );
  REQUIRE( mainWindow.contains( QStringLiteral( "The autosave copy was written WITHOUT the SICNU data catalog" ) ) );

  // UI3-03-F02: the ROI worker never dereferences the widget — the epoch is
  // shared state captured by value.
  const QString roiWidget = readSource( "/src/app/widgets/roi_statistics_widget.cpp" );
  const QString roiHeader = readSource( "/src/app/widgets/roi_statistics_widget.h" );
  REQUIRE( roiHeader.contains( QStringLiteral( "std::shared_ptr<std::atomic<uint64_t>> m_requestEpoch" ) ) );
  REQUIRE( roiWidget.contains( QStringLiteral( "epoch->load() != reqId" ) ) );
  REQUIRE( !roiWidget.contains( QStringLiteral( "!self || *self->m_requestEpoch != reqId) {" ) ) );

  // UI3-03-F06: pixel corners are clamped in the double domain before the
  // int conversion (the old path cast an out-of-range double — UB — and
  // clamped the wrapped value).
  REQUIRE( roiWidget.contains( QStringLiteral( "const auto clampToRaster = []( double value, int size )" ) ) );
  REQUIRE( !roiWidget.contains( QStringLiteral( "static_cast<int>(std::floor(pxMin))" ) ) );
  REQUIRE( !roiWidget.contains( QStringLiteral( "static_cast<int>(std::ceil(pxMax))" ) ) );
}
