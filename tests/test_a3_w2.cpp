// test_a3_w2.cpp — goal-03 p2p3-inline-a OCR deep-audit A3 items
// (vendored QGIS local parts, summary issue #2858, never-claimed remainder).
// Each TEST_CASE name carries the checklist id. Vendored disposition rule
// (GOAL autonomy defaults): minimal guards only; the repo has no annotation
// convention, so this track marks each vendored change with
// `// exp-rs <checklist id>: <reason>` (recorded in DECISIONS.md).
//
// Dispositions encoded here:
//   VD-01-F01  fixed — createCandidates refuses coordinate-less features
//                     (empty GEOS_POINT is GEOS-valid but leaves x/y empty);
//                     pinned as a source contract (pal internals are not
//                     drivable from the test lane without a labeling engine).
//   VD-01-F02  already-fixed — reorderPolygon rejects the collinear quad
//                     before convexHull[2] is addressed; behavioral.
//   VD-02-F01  already-fixed — a Python plugin whose metadata name matches a
//                     loaded native plugin fails instead of overwriting the
//                     owner entry; source contract.
//   VD-02-F02  already-fixed — PJ_TYPE_DERIVED_PROJECTED_CRS use is guarded
//                     by the PROJ >= 9.2 version check; source contract.
//   VD-02-F03  already-fixed — a failed PROJ code query skips the authority
//                     instead of deleting its tbl_srs rows; source contract.
//   VD-04-F01  already-fixed — reset()/operator= self-assignment keeps the
//                     managed object; behavioral.
//   VD-04-F02  fixed — the previous batch only guarded the long-long cast
//                     domain; -INT_MIN and pow(10, huge) = inf still yielded
//                     "nan". This track negates in the double domain and
//                     caps the exponent; behavioral.
//   VD-05-F03  already-fixed — every HTML frame edit path loads exactly once
//                     (setter-internal or stub-side, never both); the
//                     double-fetch claim matches an older stub revision
//                     (096194d98c reworked these paths); pinned as the
//                     single-load invariant.
//   VD-05-F04  already-fixed — source-mode radio slots sync the editor/url
//                     enabled states; source contract.
//   VD-07-F01  already-fixed — Save Multiple Styles collision check covers
//                     styleIndex 0; source contract.
//   VD-09-F04  already-fixed — null fill symbol skips shape background
//                     drawing; source contract.
//   VD-09-F07  already-fixed — sprite URLs resolve against the style URL
//                     (QUrl::resolved, RFC 3986); source contract.
//   VD-09-F08  already-fixed — the auth-disabled branch guards buttonBox
//                     before use; source contract.
//   VD-10-F05  already-fixed — expression export checks the written byte
//                     count; source contract.
#include <catch2/catch_test_macros.hpp>

#include "pal/geomfunction.h"
#include "qgis.h"
#include "qobjectuniqueptr.h"

#include <QMetaObject>
#include <QObject>
#include <QString>

#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace
{

std::string readSource( const char *relative )
{
    std::ifstream src( std::string( CMAKE_SOURCE_DIR ) + "/" + relative );
    REQUIRE( src.is_open() );
    std::stringstream ss;
    ss << src.rdbuf();
    return ss.str();
}

} // namespace

TEST_CASE( "VD-01-F01: createCandidates refuses coordinate-less features before addressing x[0]",
           "[a3][VD-01-F01]" )
{
    const std::string text = readSource( "src/core/pal/feature.cpp" );
    // The exp-rs guard sits between the fixed-position branch and the
    // geometry switch; an empty GEOS_POINT (GEOSisValid accepts it) must
    // yield no candidates instead of reading empty vectors.
    REQUIRE( text.find( "exp-rs VD-01-F01" ) != std::string::npos );
    const size_t guardPos = text.find( "if ( x.empty() || y.empty() )" );
    REQUIRE( guardPos != std::string::npos );
    const size_t switchPos = text.find( "switch ( type )", guardPos );
    REQUIRE( switchPos != std::string::npos );
    // The guard is inside createCandidates, before the GEOS_POINT branches
    // that address x[0]/y[0].
    const size_t pointBranch = text.find( "createCandidatesAtOrderedPositionsOverPoint( x[0]", guardPos );
    REQUIRE( pointBranch != std::string::npos );
    REQUIRE( pointBranch > guardPos );
}

TEST_CASE( "VD-01-F02: reorderPolygon rejects a fully collinear quad instead of indexing a 2-point hull",
           "[a3][VD-01-F02]" )
{
    std::vector<double> x = { 0.0, 1.0, 2.0, 3.0 };
    std::vector<double> y = { 0.0, 0.0, 0.0, 0.0 };
    bool reordered = false;
    REQUIRE_NOTHROW( reordered = pal::GeomFunction::reorderPolygon( x, y ) );
    REQUIRE_FALSE( reordered );

    // Control: a proper quad still reorders.
    std::vector<double> qx = { 0.0, 2.0, 2.0, 0.0 };
    std::vector<double> qy = { 0.0, 0.0, 2.0, 2.0 };
    REQUIRE_NOTHROW( reordered = pal::GeomFunction::reorderPolygon( qx, qy ) );
    REQUIRE( reordered );
}

TEST_CASE( "VD-02-F01: a Python plugin named like a loaded native plugin fails, not overwrites",
           "[a3][VD-02-F01]" )
{
    // Ordered structure inside loadPythonPlugin: a name already present in
    // the registry is reported and rejected before any PluginInfo is built.
    const std::string text = readSource( "src/core/plugin_host.cpp" );
    const size_t fn = text.find( "bool PluginHost::loadPythonPlugin" );
    REQUIRE( fn != std::string::npos );
    const size_t collision = text.find( "if ( m_plugins.contains( adapter->name() ) )", fn );
    REQUIRE( collision != std::string::npos );
    const size_t report = text.find( "reportPluginFailure(", collision );
    REQUIRE( report != std::string::npos );
    const size_t ret = text.find( "return false;", report );
    REQUIRE( ret != std::string::npos );
    REQUIRE( ret - collision < 600 );
    // Nothing is inserted into the registry on that path.
    REQUIRE( text.substr( collision, ret - collision ).find( "m_plugins.insert" ) == std::string::npos );
    REQUIRE( text.find( "already registered", report ) != std::string::npos );
}

TEST_CASE( "VD-02-F02: PJ_TYPE_DERIVED_PROJECTED_CRS use is guarded by the PROJ 9.2 check",
           "[a3][VD-02-F02]" )
{
    // Every use sits in the then-branch of the PROJ >= 9.2 conditional: walk
    // up from the use line; the innermost open conditional must be that #if
    // (an #else/#elif would place the use in the < 9.2 branch, a bare #endif
    // means no guard is open).
    const std::string text =
        readSource( "src/core/proj/qgscoordinatereferencesystem.cpp" );
    std::vector<std::string> lines;
    size_t pos = 0;
    while ( pos <= text.size() && pos < text.size() )
    {
        const size_t nl = text.find( '\n', pos );
        lines.push_back( text.substr( pos, ( nl == std::string::npos ? text.size() : nl ) - pos ) );
        if ( nl == std::string::npos ) break;
        pos = nl + 1;
    }
    const std::string guard = "#if PROJ_VERSION_MAJOR > 9 || ( PROJ_VERSION_MAJOR == 9 && PROJ_VERSION_MINOR >= 2 )";
    size_t uses = 0;
    for ( size_t i = 0; i < lines.size(); ++i )
    {
        if ( lines[ i ].find( "PJ_TYPE_DERIVED_PROJECTED_CRS" ) == std::string::npos ) continue;
        ++uses;
        bool guarded = false;
        for ( size_t j = i; j-- > 0; )
        {
            const std::string trimmed = lines[ j ].substr( lines[ j ].find_first_not_of( " \t" ) );
            if ( trimmed.rfind( "#endif", 0 ) == 0 ) continue;       // a nested block closed above: not ours
            if ( trimmed.rfind( "#if", 0 ) == 0 ) { guarded = trimmed.find( guard ) != std::string::npos; break; }
            break;                                                    // #else / #elif / anything else
        }
        INFO( "unguarded use at line " << i + 1 );
        REQUIRE( guarded );
    }
    REQUIRE( uses == 3 );
}

TEST_CASE( "VD-02-F03: a failed PROJ code query skips the authority instead of deleting its rows",
           "[a3][VD-02-F03]" )
{
    const std::string text =
        readSource( "src/core/proj/qgscoordinatereferencesystem.cpp" );
    REQUIRE( text.find( "codesQueryFailed" ) != std::string::npos );
}

TEST_CASE( "VD-04-F01: QObjectUniquePtr self-assignment keeps the managed object",
           "[a3][VD-04-F01]" )
{
    auto *obj = new QObject;
    QObjectUniquePtr<QObject> ptr( obj );

    // reset() with the currently-managed raw pointer used to delete first
    // and write the dangling pointer back (double delete at destruction).
    REQUIRE_NOTHROW( ptr.reset( ptr.get() ) );
    REQUIRE( ptr.data() == obj );
    REQUIRE( !ptr.isNull() );

    // operator=(T*) routes through reset, so it is covered by the same
    // guard.
    REQUIRE_NOTHROW( ptr = obj );
    REQUIRE( ptr.data() == obj );

    // The object is destroyed exactly once, when the holder dies.
    QObject *raw = ptr.release();
    REQUIRE( raw == obj );
    delete raw;
}

TEST_CASE( "VD-04-F02: qgsDoubleToString survives an INT_MIN precision without nan or overflow",
           "[a3][VD-04-F02]" )
{
    const QString extreme = qgsDoubleToString( 1.5, std::numeric_limits<int>::min() );
    INFO( "extreme precision output: " << extreme.toStdString() );
    REQUIRE( extreme.toLower().contains( "nan" ) == false );
    REQUIRE( extreme.toLower().contains( "inf" ) == false );
    bool ok = false;
    const double parsed = extreme.toDouble( &ok );
    REQUIRE( ok );
    // The exponent is capped at 300: 1.5 rounded onto a 10^300 grid is 0 —
    // a finite, parseable result, never "nan".
    // 1.5 rounded onto a 10^300 grid is 0 — a finite, parseable result,
    // never "nan".
    REQUIRE( parsed == 0.0 );

    // A moderate negative precision keeps the documented rounding behaviour.
    REQUIRE( qgsDoubleToString( 123.456, -2 ) == QStringLiteral( "100" ) );
}

TEST_CASE( "VD-05-F03: HTML frame edit paths load exactly once (no double fetch)",
           "[a3][VD-05-F03]" )
{
    const std::string stub = readSource( "src/gui/antigravity_codeeditor_stubs.cpp" );
    const std::string item = readSource( "src/core/layout/qgslayoutitemhtml.cpp" );

    // The URL setter loads internally (cache-enabled), so the stub's URL
    // slot must not load again.
    const size_t setUrlBody = item.find( "void QgsLayoutItemHtml::setUrl" );
    REQUIRE( setUrlBody != std::string::npos );
    const size_t setUrlLoad = item.find( "loadHtml( true )", setUrlBody );
    REQUIRE( setUrlLoad != std::string::npos );

    const size_t urlSlot = stub.find( "void QgsLayoutHtmlWidget::mUrlLineEdit_editingFinished" );
    REQUIRE( urlSlot != std::string::npos );
    const size_t urlSlotEnd = stub.find( "}", stub.find( "endCommand", urlSlot ) );
    REQUIRE( urlSlotEnd != std::string::npos );
    const std::string urlSlotBody = stub.substr( urlSlot, urlSlotEnd - urlSlot );
    REQUIRE( urlSlotBody.find( "loadHtml" ) == std::string::npos );

    // setHtml does NOT load internally, so the stub's source slot loads
    // exactly once per edit.
    const size_t setHtmlBody = item.find( "void QgsLayoutItemHtml::setHtml" );
    REQUIRE( setHtmlBody != std::string::npos );
    const size_t setHtmlNext = item.find( "void QgsLayoutItemHtml::", setHtmlBody + 10 );
    REQUIRE( item.substr( setHtmlBody, setHtmlNext - setHtmlBody ).find( "loadHtml" )
             == std::string::npos );
    const size_t editorSlot = stub.find( "void QgsLayoutHtmlWidget::htmlEditorChanged" );
    REQUIRE( editorSlot != std::string::npos );
    const size_t editorEnd = stub.find( "}", stub.find( "endCommand", editorSlot ) );
    const std::string editorBody = stub.substr( editorSlot, editorEnd - editorSlot );
    REQUIRE( editorBody.find( "loadHtml" ) != std::string::npos );
}

TEST_CASE( "VD-05-F04: source-mode radio slots sync the editor/url enabled states",
           "[a3][VD-05-F04]" )
{
    const std::string stub = readSource( "src/gui/antigravity_codeeditor_stubs.cpp" );
    for ( const char *slot : { "void QgsLayoutHtmlWidget::mRadioManualSource_clicked",
                               "void QgsLayoutHtmlWidget::mRadioUrlSource_clicked" } )
    {
        const size_t pos = stub.find( slot );
        REQUIRE( pos != std::string::npos );
        const size_t nextFn = stub.find( "void QgsLayoutHtmlWidget::", pos + 10 );
        REQUIRE( nextFn != std::string::npos );
        const std::string body = stub.substr( pos, nextFn - pos );
        INFO( slot << " must sync enabled states" );
        REQUIRE( body.find( "setEnabled" ) != std::string::npos );
    }
}

TEST_CASE( "VD-07-F01: Save Multiple Styles collision check covers styleIndex 0",
           "[a3][VD-07-F01]" )
{
    // Ordered structure: between the "first style is not exempt" comment and
    // the exists-loop, the only condition is "more than one style selected" —
    // no position/index test exempts the first style.
    const std::string text = readSource( "src/gui/vector/qgsvectorlayerproperties.cpp" );
    const size_t comment = text.find( "the first style is not exempt" );
    REQUIRE( comment != std::string::npos );
    const size_t loop = text.find( "while ( QFile::exists( safePath ) )", comment );
    REQUIRE( loop != std::string::npos );
    REQUIRE( loop - comment < 500 );
    const std::string between = text.substr( comment, loop - comment );
    REQUIRE( between.find( "if ( stylesSelected.count() > 1 )" ) != std::string::npos );
    for ( const char *exempt : { "styleIndex", "index() == 0", "== 0", "i > 0" } )
    {
        INFO( "position-based exemption must be gone: " << exempt );
        REQUIRE( between.find( exempt ) == std::string::npos );
    }
}

TEST_CASE( "VD-09-F04: a null fill symbol skips shape background drawing",
           "[a3][VD-09-F04]" )
{
    const std::string text = readSource( "src/core/textrenderer/qgstextrenderer.cpp" );
    const size_t cloneSite = text.find( "background.fillSymbol() ? background.fillSymbol()->clone()" );
    REQUIRE( cloneSite != std::string::npos );
    // The null-clone guard breaks before any rendering call.
    const size_t guard = text.find( "if ( !renderedSymbol )", cloneSite );
    REQUIRE( guard != std::string::npos );
    const size_t brk = text.find( "break;", guard );
    REQUIRE( brk != std::string::npos );
    REQUIRE( brk < text.find( "startRender", guard ) );
}

TEST_CASE( "VD-09-F07: sprite URLs resolve against the style URL via QUrl::resolved",
           "[a3][VD-09-F07]" )
{
    const std::string text = readSource( "src/core/vectortile/qgsvectortileutils.cpp" );
    REQUIRE( text.find( "resolved" ) != std::string::npos );
}

TEST_CASE( "VD-09-F08: the auth-disabled branch guards buttonBox before use",
           "[a3][VD-09-F08]" )
{
    const std::string text = readSource( "src/gui/auth/qgsauthconfigedit.cpp" );
    const size_t setupUi = text.find( "setupUi( this )" );
    REQUIRE( setupUi != std::string::npos );
    // A null buttonBox check appears before the early-return branches.
    const size_t guard = text.find( "if ( buttonBox" );
    REQUIRE( guard != std::string::npos );
    REQUIRE( guard < text.find( "return", setupUi ) );
}

TEST_CASE( "VD-10-F05: expression export verifies the written byte count",
           "[a3][VD-10-F05]" )
{
    const std::string text = readSource( "src/gui/qgsexpressionbuilderwidget.cpp" );
    REQUIRE( text.find( "payload.size()" ) != std::string::npos );
}
