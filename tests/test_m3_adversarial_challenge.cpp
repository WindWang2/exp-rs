#include <catch2/catch_test_macros.hpp>

#include "widgets/rs_toolbar_flow_host.h"
#include "widgets/rs_empty_state_widget.h"
#include "log_panel.h"

#include <QApplication>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QToolBar>
#include <QAction>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QPushButton>
#include <QLabel>
#include <QSplitter>
#include <QGroupBox>
#include <QDialogButtonBox>
#include <QMouseEvent>
#include <QFile>
#include <QDir>
#include <QSettings>
#include <QTest>
#include <QPointer>
#include <cmath>

static void ensureApp()
{
    if ( !qApp )
    {
        static int argc = 1;
        static char arg0[] = "test_m3_adversarial_challenge";
        static char *argv[] = { arg0, nullptr };
        new QApplication( argc, argv );
    }
}

// Independent oracle for the toolbar row contract (#1819): a fixed font and
// the documented constants, rather than the production helper under test.
static int expectedRowHeight( const RsToolbarFlowHost &host )
{
    return qMax( 32, host.fontMetrics().height() + 10 );
}

struct ScopedSettingsIdentity
{
    QString oldOrg = QCoreApplication::organizationName();
    QString oldApp = QCoreApplication::applicationName();
    explicit ScopedSettingsIdentity( const QString &appName )
    {
        QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-m3-test-%1" ).arg( QCoreApplication::applicationPid() ) );
        QCoreApplication::setApplicationName( appName );
        QSettings().clear();
    }
    ~ScopedSettingsIdentity()
    {
        QSettings settings;
        settings.clear();
        settings.sync();
        QFile::remove( settings.fileName() );
        QCoreApplication::setOrganizationName( oldOrg );
        QCoreApplication::setApplicationName( oldApp );
    }
};

// Relative luminance according to WCAG 2.1
static double relativeLuminance( const QColor &c )
{
    auto channel = []( double v ) {
        v /= 255.0;
        return ( v <= 0.03928 ) ? ( v / 12.92 ) : std::pow( ( v + 0.055 ) / 1.055, 2.4 );
    };
    double r = channel( c.red() );
    double g = channel( c.green() );
    double b = channel( c.blue() );
    return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

static double contrastRatio( const QColor &c1, const QColor &c2 )
{
    double l1 = relativeLuminance( c1 );
    double l2 = relativeLuminance( c2 );
    if ( l1 < l2 )
        std::swap( l1, l2 );
    return ( l1 + 0.05 ) / ( l2 + 0.05 );
}

static QString readThemeSource( const QString &relativePath )
{
#ifdef CMAKE_SOURCE_DIR
    QFile exact( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
    if ( exact.open( QIODevice::ReadOnly | QIODevice::Text ) )
        return QString::fromUtf8( exact.readAll() );
#endif
    QFile fallback( relativePath );
    if ( fallback.open( QIODevice::ReadOnly | QIODevice::Text ) )
        return QString::fromUtf8( fallback.readAll() );
    return {};
}

static QColor qssTokenColor( const QString &qss, const QString &token )
{
    // Both shipped stylesheets carry a token header comment, in two layouts:
    // styles.qss puts one token per line (" * surface.panel    #FFFFFF"),
    // while styles-dark.qss groups tokens with '·' separators on shared lines
    // ("surface.canvas #1A1D23 · surface.panel #1E2229 · ...", that way since
    // the file's creation in 04e997426a). The old "\n * <token>" search matched
    // only the light layout and never even reached the dark contrast numbers.
    // Scan the leading comment for "<token> <blanks> #RRGGBB" with exact token
    // boundaries — still read straight from the stylesheet, never hard-coded.
    const int commentEnd = qss.indexOf( QStringLiteral( "*/" ) );
    REQUIRE( commentEnd > 0 );
    const QString header = qss.left( commentEnd );
    const auto isBlank = []( QChar c ) { return c == QLatin1Char( ' ' ) || c == QLatin1Char( '\t' ); };

    int from = 0;
    while ( true )
    {
        const int pos = header.indexOf( token, from );
        if ( pos < 0 )
            break;
        const bool leftOk = pos == 0
                            || header.at( pos - 1 ).isSpace()
                            || header.at( pos - 1 ) == QLatin1Char( '*' )
                            || header.at( pos - 1 ) == QChar( 0x00B7 ); // '·'
        int cursor = pos + token.size();
        const bool sepOk = cursor < header.size() && isBlank( header.at( cursor ) );
        while ( cursor < header.size() && isBlank( header.at( cursor ) ) )
            ++cursor;
        const bool hashOk = cursor + 7 <= header.size()
                            && header.at( cursor ) == QLatin1Char( '#' );
        from = pos + 1;
        if ( !( leftOk && sepOk && hashOk ) )
            continue;
        const QString hex = header.mid( cursor, 7 );
        bool hexOk = true;
        for ( int k = 1; k < hex.size(); ++k )
        {
            const QChar c = hex.at( k );
            hexOk = hexOk && ( ( c >= QLatin1Char( '0' ) && c <= QLatin1Char( '9' ) )
                               || ( c >= QLatin1Char( 'a' ) && c <= QLatin1Char( 'f' ) )
                               || ( c >= QLatin1Char( 'A' ) && c <= QLatin1Char( 'F' ) ) );
        }
        if ( !hexOk )
            continue;
        const QColor color( hex );
        REQUIRE( color.isValid() );
        return color;
    }
    FAIL( "token not found in stylesheet header comment" );
    return QColor();
}

static QColor qssPrimaryButtonTextColor( const QString &qss )
{
    const int selectorPos = qss.indexOf( QStringLiteral( "QPushButton[primary=\"true\"]" ) );
    REQUIRE( selectorPos >= 0 );
    const int openBrace = qss.indexOf( QLatin1Char( '{' ), selectorPos );
    const int closeBrace = qss.indexOf( QLatin1Char( '}' ), openBrace );
    REQUIRE( openBrace > selectorPos );
    REQUIRE( closeBrace > openBrace );
    const QStringList lines = qss.mid( openBrace + 1, closeBrace - openBrace - 1 ).split( QLatin1Char( '\n' ) );
    for ( QString line : lines )
    {
        line = line.trimmed();
        if ( line.startsWith( QStringLiteral( "color:" ) ) )
        {
            const int hashPos = line.indexOf( QLatin1Char( '#' ) );
            REQUIRE( hashPos >= 0 );
            const QColor color( line.mid( hashPos, 7 ) );
            REQUIRE( color.isValid() );
            return color;
        }
    }
    FAIL( "primary button QSS block has no color declaration" );
    return QColor();
}

// =============================================================================
// DOMAIN 1: RsToolbarFlowHost & Ribbon Dock Layout Stability & Stress Tests
// =============================================================================

TEST_CASE( "RsToolbarFlowHost dynamic resizing, row calculation, and boundary stress", "[m3][toolbar][stress]" )
{
    ensureApp();

    RsToolbarFlowHost host;
    QFont fixedFont;
    fixedFont.setPixelSize( 20 );
    host.setFont( fixedFont );
    host.resize( 800, 100 );

    SECTION( "Initial state with 0 toolbars" )
    {
        REQUIRE_FALSE( host.hasProductToolbars() );
        REQUIRE( host.usedRows() == 0 );
        REQUIRE( host.usedHeight() == 0 );
    }

    SECTION( "Single toolbar dynamic resizing and single-row collapse" )
    {
        auto *tb1 = new QToolBar( QStringLiteral( "tb1" ), &host );
        tb1->setObjectName( QStringLiteral( "tb1" ) );
        tb1->addAction( QStringLiteral( "Action 1" ) );
        tb1->addAction( QStringLiteral( "Action 2" ) );

        QSignalSpy spy( &host, &RsToolbarFlowHost::geometryChanged );

        host.setProductToolbars( { tb1 } );
        host.applyVisibility( { { tb1, true } } );

        REQUIRE( host.hasProductToolbars() );
        REQUIRE( host.usedRows() == 1 );
        REQUIRE( host.usedHeight() == expectedRowHeight( host ) );
        REQUIRE( spy.count() >= 1 );

        // Resize host to various widths: wide, medium, narrow, extreme
        const int widths[] = { 1920, 1200, 800, 400, 200, 100, 50, 1, 0, 4000 };
        for ( int w : widths )
        {
            host.resize( w, 100 );
            REQUIRE( host.usedRows() == 1 );
            REQUIRE( host.usedHeight() == expectedRowHeight( host ) );
            REQUIRE( host.height() == expectedRowHeight( host ) );
        }
    }

    SECTION( "Multiple toolbars flow wrapping and max 2 rows constraint" )
    {
        QList<QToolBar *> bars;
        for ( int i = 0; i < 6; ++i )
        {
            auto *tb = new QToolBar( QStringLiteral( "tb_%1" ).arg( i ), &host );
            tb->setObjectName( QStringLiteral( "tb_%1" ).arg( i ) );
            tb->addAction( QStringLiteral( "Act_%1" ).arg( i ) );
            bars.append( tb );
        }

        host.setProductToolbars( bars );
        QHash<QToolBar *, bool> vis;
        for ( auto *tb : bars )
            vis[tb] = true;
        host.applyVisibility( vis );

        // Wide host: all fit on 1 or 2 rows
        host.resize( 3000, 100 );
        REQUIRE( host.usedRows() >= 1 );
        REQUIRE( host.usedRows() <= RsToolbarFlowHost::kMaxRows );

        // Medium host: wraps to 2 rows
        host.resize( 600, 100 );
        REQUIRE( host.usedRows() == 2 );
        REQUIRE( host.usedHeight() == 2 * expectedRowHeight( host ) );
        REQUIRE( host.height() == 2 * expectedRowHeight( host ) );

        // Very narrow host: clamped to max 2 rows
        host.resize( 150, 100 );
        REQUIRE( host.usedRows() == RsToolbarFlowHost::kMaxRows );
        REQUIRE( host.usedHeight() == 2 * expectedRowHeight( host ) );
    }

    SECTION( "Rapid visibility toggling and empty set reflow" )
    {
        QList<QToolBar *> bars;
        for ( int i = 0; i < 4; ++i )
        {
            auto *tb = new QToolBar( QStringLiteral( "rapid_tb_%1" ).arg( i ), &host );
            tb->setObjectName( QStringLiteral( "rapid_tb_%1" ).arg( i ) );
            bars.append( tb );
        }
        host.setProductToolbars( bars );

        // Rapid visibility cycles
        for ( int iter = 0; iter < 50; ++iter )
        {
            QHash<QToolBar *, bool> v;
            for ( int i = 0; i < bars.size(); ++i )
                v[bars[i]] = ( ( iter + i ) % 2 == 0 );
            host.applyVisibility( v );

            bool anyVisible = false;
            for ( bool b : v.values() )
                anyVisible |= b;

            if ( anyVisible )
            {
                REQUIRE( host.usedRows() >= 1 );
                REQUIRE( host.usedRows() <= 2 );
            }
            else
            {
                REQUIRE( host.usedRows() == 0 );
                REQUIRE( host.usedHeight() == 0 );
            }
        }

        // Hide all
        QHash<QToolBar *, bool> allHidden;
        for ( auto *tb : bars )
            allHidden[tb] = false;
        host.applyVisibility( allHidden );
        REQUIRE( host.usedRows() == 0 );
        REQUIRE( host.height() == 0 );
    }
}

TEST_CASE( "RsToolbarFlowHost resize grip interaction stress", "[m3][toolbar][resize]" )
{
    ensureApp();

    const ScopedSettingsIdentity settingsIdentity( QStringLiteral( "toolbar-resize" ) );
    RsToolbarFlowHost host;
    host.resize( 1000, 100 );

    auto *tb1 = new QToolBar( QStringLiteral( "resize_tb1" ), &host );
    tb1->setObjectName( QStringLiteral( "resize_tb1" ) );
    host.setProductToolbars( { tb1 } );
    host.applyVisibility( { { tb1, true } } );

    auto *resizeGrip = host.findChild<QWidget *>( QStringLiteral( "rsToolbarResizeGrip" ) );
    REQUIRE( resizeGrip != nullptr );

    QWidget *gripFrame = resizeGrip->parentWidget();
    REQUIRE( gripFrame != nullptr );
    const int widthBefore = gripFrame->width();

    // 1. Mouse press on resize grip
    QMouseEvent pressEv( QEvent::MouseButtonPress, QPointF( 4, 16 ), QPointF( 100, 16 ),
                         Qt::LeftButton, Qt::LeftButton, Qt::NoModifier );
    QApplication::sendEvent( resizeGrip, &pressEv );

    // 2. Mouse move to expand by +150px
    QMouseEvent moveEv( QEvent::MouseMove, QPointF( 154, 16 ), QPointF( 250, 16 ),
                        Qt::LeftButton, Qt::LeftButton, Qt::NoModifier );
    QApplication::sendEvent( resizeGrip, &moveEv );

    // 3. Mouse release
    QMouseEvent releaseEv( QEvent::MouseButtonRelease, QPointF( 154, 16 ), QPointF( 250, 16 ),
                           Qt::LeftButton, Qt::LeftButton, Qt::NoModifier );
    QApplication::sendEvent( resizeGrip, &releaseEv );

    // Verify the resize seam itself: the chip frame grew by the dragged
    // +150px delta (within layout rounding), and the release path persisted
    // the toolbar width key. usedRows alone would stay 1 even if resizing
    // were deleted entirely.
    REQUIRE( host.usedRows() == 1 );
    const int widthAfter = gripFrame->width();
    CHECK( std::abs( ( widthAfter - widthBefore ) - 150 ) <= 8 );
    const QSettings settings;
    CHECK( settings.value( QStringLiteral( "mainwindow/toolbarFlow/width/resize_tb1" ) ).toInt()
           >= widthBefore );
}

TEST_CASE( "RsToolbarFlowHost drag-and-drop reordering logic inspection", "[m3][toolbar][dnd]" )
{
    ensureApp();

    RsToolbarFlowHost host;
    host.resize( 1200, 100 );

    auto *tb0 = new QToolBar( QStringLiteral( "alpha_tb" ), &host );
    tb0->setObjectName( QStringLiteral( "alpha_tb" ) );
    auto *tb1 = new QToolBar( QStringLiteral( "beta_tb" ), &host );
    tb1->setObjectName( QStringLiteral( "beta_tb" ) );
    auto *tb2 = new QToolBar( QStringLiteral( "gamma_tb" ), &host );
    tb2->setObjectName( QStringLiteral( "gamma_tb" ) );

    host.setProductToolbars( { tb0, tb1, tb2 } );
    host.applyVisibility( { { tb0, true }, { tb1, true }, { tb2, true } } );

    auto grips = host.findChildren<QWidget *>( QStringLiteral( "rsToolbarDragGrip" ) );
    REQUIRE( grips.size() == 3 );

    // Simulate drag start on first toolbar grip
    QWidget *grip0 = grips.at( 0 );
    QMouseEvent pressEv( QEvent::MouseButtonPress, QPointF( 4, 16 ), grip0->mapToGlobal( QPoint( 4, 16 ) ),
                         Qt::LeftButton, Qt::LeftButton, Qt::NoModifier );
    QApplication::sendEvent( grip0, &pressEv );

    // Move across screen to simulate drag over second and third toolbar
    QMouseEvent moveEv( QEvent::MouseMove, QPointF( 500, 16 ), host.mapToGlobal( QPoint( 500, 16 ) ),
                        Qt::LeftButton, Qt::LeftButton, Qt::NoModifier );
    QApplication::sendEvent( grip0, &moveEv );

    // Release over third toolbar position
    QMouseEvent releaseEv( QEvent::MouseButtonRelease, QPointF( 500, 16 ), host.mapToGlobal( QPoint( 500, 16 ) ),
                           Qt::LeftButton, Qt::LeftButton, Qt::NoModifier );
    QApplication::sendEvent( grip0, &releaseEv );

    // Host should remain healthy and reflowed
    REQUIRE( host.usedRows() >= 1 );
    REQUIRE( host.usedRows() <= 2 );
}

// =============================================================================
// DOMAIN 2: QSS Theme Switching & Visual Contrast Stress Tests
// =============================================================================

TEST_CASE( "QSS theme files validity and switching stress", "[m3][qss][theme]" )
{
    ensureApp();

#ifdef CMAKE_SOURCE_DIR
    const QString repoRoot = QString::fromUtf8( CMAKE_SOURCE_DIR );
#else
    const QString repoRoot = QDir::currentPath();
#endif
    QString lightPath = QDir( repoRoot ).filePath( QStringLiteral( "resources/styles.qss" ) );
    QString darkPath = QDir( repoRoot ).filePath( QStringLiteral( "resources/styles-dark.qss" ) );

    QFile fl( lightPath );
    REQUIRE( fl.open( QIODevice::ReadOnly | QIODevice::Text ) );
    QString lightQss = QString::fromUtf8( fl.readAll() );
    fl.close();
    REQUIRE_FALSE( lightQss.isEmpty() );

    QFile fd( darkPath );
    REQUIRE( fd.open( QIODevice::ReadOnly | QIODevice::Text ) );
    QString darkQss = QString::fromUtf8( fd.readAll() );
    fd.close();
    REQUIRE_FALSE( darkQss.isEmpty() );

    // Create a composite test window with all M3 components
    QWidget container;
    auto *lay = new QVBoxLayout( &container );

    auto *emptyWidget = new sicnu::RsEmptyStateWidget(
        QStringLiteral( "l_yer_st_ck" ),
        QStringLiteral( "测试标题" ),
        QStringLiteral( "测试描述说明文本" ),
        QStringLiteral( "操作按钮" ),
        &container );
    lay->addWidget( emptyWidget );

    auto *btnBox = new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &container );
    lay->addWidget( btnBox );

    auto *grp = new QGroupBox( QStringLiteral( "分组框" ), &container );
    lay->addWidget( grp );

    container.resize( 600, 400 );
    container.show();

    // 100 rapid theme switches
    for ( int i = 0; i < 100; ++i )
    {
        if ( i % 2 == 0 )
            qApp->setStyleSheet( lightQss );
        else
            qApp->setStyleSheet( darkQss );

        qApp->processEvents();
    }

    // Reset to light
    qApp->setStyleSheet( lightQss );
    qApp->processEvents();

    REQUIRE( emptyWidget->title() == QStringLiteral( "测试标题" ) );
    REQUIRE( emptyWidget->isActionVisible() );
}

TEST_CASE( "QSS Empty State and Widget Contrast Analysis", "[m3][qss][contrast]" )
{
    // Parse the shipped QSS token header and primary-button rule. Hand-copied
    // constants would keep passing after a real stylesheet contrast regression.
    const QString lightQss = readThemeSource( QStringLiteral( "resources/styles.qss" ) );
    const QString darkQss = readThemeSource( QStringLiteral( "resources/styles-dark.qss" ) );
    REQUIRE_FALSE( lightQss.isEmpty() );
    REQUIRE_FALSE( darkQss.isEmpty() );

    const QColor lightBg = qssTokenColor( lightQss, QStringLiteral( "surface.panel" ) );
    const QColor lightCanvasBg = qssTokenColor( lightQss, QStringLiteral( "surface.canvas" ) );
    const QColor lightTitle = qssTokenColor( lightQss, QStringLiteral( "ink.primary" ) );
    const QColor lightDesc = qssTokenColor( lightQss, QStringLiteral( "ink.secondary" ) );
    const QColor lightAccent = qssTokenColor( lightQss, QStringLiteral( "accent" ) );
    const QColor lightBtnText = qssPrimaryButtonTextColor( lightQss );

    const QColor darkBg = qssTokenColor( darkQss, QStringLiteral( "surface.panel" ) );
    const QColor darkCanvasBg = qssTokenColor( darkQss, QStringLiteral( "surface.canvas" ) );
    const QColor darkTitle = qssTokenColor( darkQss, QStringLiteral( "ink.primary" ) );
    const QColor darkDesc = qssTokenColor( darkQss, QStringLiteral( "ink.secondary" ) );
    const QColor darkAccent = qssTokenColor( darkQss, QStringLiteral( "accent" ) );
    const QColor darkBtnText = qssPrimaryButtonTextColor( darkQss );

    SECTION( "Light Theme WCAG AA Contrast Ratios" )
    {
        double titleContrast = contrastRatio( lightTitle, lightBg );
        double descContrast = contrastRatio( lightDesc, lightBg );
        double btnContrast = contrastRatio( lightBtnText, lightAccent );

        REQUIRE( titleContrast >= 4.5 );
        REQUIRE( descContrast >= 4.5 );
        REQUIRE( btnContrast >= 4.5 );
    }

    SECTION( "Dark Theme WCAG AA Contrast Ratios" )
    {
        double titleContrast = contrastRatio( darkTitle, darkBg );
        double descContrast = contrastRatio( darkDesc, darkBg );
        double btnContrast = contrastRatio( darkBtnText, darkAccent );

        REQUIRE( titleContrast >= 4.5 );
        REQUIRE( descContrast >= 4.5 );
        REQUIRE( btnContrast >= 4.5 );
    }
}

// =============================================================================
// DOMAIN 3: Empty State CTA Button Interactions & Parent Lifecycle Safety
// =============================================================================

TEST_CASE( "RsEmptyStateWidget permutation and stress mutations", "[m3][emptystate][mutators]" )
{
    ensureApp();

    sicnu::RsEmptyStateWidget widget(
        QStringLiteral( "init_icon" ),
        QStringLiteral( "Init Title" ),
        QStringLiteral( "Init Desc" ),
        QStringLiteral( "Init Action" ) );

    for ( int i = 0; i < 500; ++i )
    {
        QString t = QStringLiteral( "Title %1" ).arg( i );
        QString d = QStringLiteral( "Desc %1" ).arg( i );
        QString a = ( i % 3 == 0 ) ? QString() : QStringLiteral( "Action %1" ).arg( i );

        widget.setTitle( t );
        widget.setDescription( d );
        widget.setActionText( a );
        widget.setActionVisible( ( i % 2 == 0 ) );

        REQUIRE( widget.title() == t );
        REQUIRE( widget.description() == d );
        REQUIRE( widget.actionText() == a );
        if ( a.isEmpty() || i % 2 != 0 )
        {
            REQUIRE_FALSE( widget.isActionVisible() );
        }
        else
        {
            REQUIRE( widget.isActionVisible() );
        }
    }
}

TEST_CASE( "RsEmptyStateWidget CTA click dispatch and signal connections", "[m3][emptystate][signals]" )
{
    ensureApp();

    sicnu::RsEmptyStateWidget widget(
        QStringLiteral( "mos_ic" ),
        QStringLiteral( "标题" ),
        QStringLiteral( "描述" ),
        QStringLiteral( "点击我" ) );

    QSignalSpy spy( &widget, &sicnu::RsEmptyStateWidget::actionClicked );

    auto *btn = widget.findChild<QPushButton *>( QStringLiteral( "rsEmptyStateBtn" ) );
    REQUIRE( btn != nullptr );

    for ( int i = 1; i <= 10; ++i )
    {
        btn->click();
        REQUIRE( spy.count() == i );
    }

    QTest::mouseClick( btn, Qt::LeftButton );
    REQUIRE( spy.count() == 11 );

    btn->setEnabled( false );
    QTest::mouseClick( btn, Qt::LeftButton );
    REQUIRE( spy.count() == 11 );
}

TEST_CASE( "Empty State lifecycle and parent container destruction safety", "[m3][emptystate][lifecycle]" )
{
    ensureApp();

    SECTION( "Destroying parent QStackedWidget automatically cleans child RsEmptyStateWidget" )
    {
        QPointer<sicnu::RsEmptyStateWidget> childPtr;
        {
            auto *stack = new QStackedWidget();
            auto *empty = new sicnu::RsEmptyStateWidget(
                QStringLiteral( "icon" ),
                QStringLiteral( "title" ),
                QStringLiteral( "desc" ),
                QStringLiteral( "act" ),
                stack );
            childPtr = empty;
            stack->addWidget( empty );
            REQUIRE( childPtr != nullptr );
            delete stack;
        }
        REQUIRE( childPtr.isNull() );
    }

    SECTION( "Deleting RsEmptyStateWidget before parent container does not corrupt parent" )
    {
        auto *stack = new QStackedWidget();
        auto *empty = new sicnu::RsEmptyStateWidget(
            QStringLiteral( "icon" ),
            QStringLiteral( "title" ),
            QStringLiteral( "desc" ),
            QStringLiteral( "act" ),
            stack );
        stack->addWidget( empty );
        stack->setCurrentWidget( empty );

        delete empty;

        REQUIRE( stack->count() == 0 );
        auto *label = new QLabel( QStringLiteral( "new widget" ), stack );
        stack->addWidget( label );
        REQUIRE( stack->count() == 1 );
        delete stack;
    }

    SECTION( "Standalone RsEmptyStateWidget without parent deletes cleanly" )
    {
        for ( int i = 0; i < 50; ++i )
        {
            auto *w = new sicnu::RsEmptyStateWidget(
                QStringLiteral( "standalone" ),
                QStringLiteral( "title" ),
                QStringLiteral( "desc" ) );
            delete w;
        }
    }
}

TEST_CASE( "Host panel empty state transitions and interactions", "[m3][panels][emptystate]" )
{
    ensureApp();

    SECTION( "LogPanel empty state initialization and message filter inspection" )
    {
        LogPanel logPanel;
        auto *stack = logPanel.findChild<QStackedWidget *>( QStringLiteral( "rsLogTextStack" ) );
        REQUIRE( stack != nullptr );
        // Initially empty state is visible (index 1)
        REQUIRE( stack->currentIndex() == 1 );

        auto *emptyWidget = logPanel.findChild<sicnu::RsEmptyStateWidget *>();
        REQUIRE( emptyWidget != nullptr );
        REQUIRE( emptyWidget->title() == QStringLiteral( "No system log yet" ) );
    }

}
