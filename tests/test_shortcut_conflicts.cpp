// test_shortcut_conflicts.cpp — keyboard/a11y guardrail (UX 4.0, Milestone G)
//
// The hidden menu bar is the app's action/shortcut registry; two actions
// claiming the same QKeySequence in overlapping scope makes the binding
// unpredictable. This source-scan walks every QKeySequence literal and
// standard-sequence declaration in the shell action host and fails when one
// key sequence is claimed twice (explicit, commented whitelist entries are
// allowed so real conflicts must be a documented decision).
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>

#include <algorithm>

namespace {

QString readSource( const QString &relativePath )
{
    const QStringList candidates = {
        QStringLiteral( "%1/%2" ).arg( QStringLiteral( CMAKE_SOURCE_DIR ), relativePath ),
        QStringLiteral( "../%1" ).arg( relativePath ),
        relativePath,
    };
    for ( const QString &path : candidates )
    {
        QFile f( path );
        if ( f.open( QIODevice::ReadOnly | QIODevice::Text ) )
            return QString::fromUtf8( f.readAll() );
    }
    return {};
}

struct SequenceUse
{
    QString sequence;
    int line = 0;
};

// Qt's StandardKey-to-sequence table lives in QtGui, while this scanner is a
// QtCore-only target. Canonicalize the small explicit vocabulary used by the
// scanned shell sources instead; unknown future standard keys keep the old
// std:<name> spelling rather than pretending to be a literal sequence.
QString normalizeSequenceText( const QString &text )
{
    QString key = text.simplified().remove( QLatin1Char( ' ' ) ).toUpper();
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
    bool meta = false;
    while ( true )
    {
        if ( key.startsWith( QLatin1String( "CTRL+" ) ) )
        {
            ctrl = true;
            key.remove( 0, 5 );
        }
        else if ( key.startsWith( QLatin1String( "CONTROL+" ) ) )
        {
            ctrl = true;
            key.remove( 0, 8 );
        }
        else if ( key.startsWith( QLatin1String( "SHIFT+" ) ) )
        {
            shift = true;
            key.remove( 0, 6 );
        }
        else if ( key.startsWith( QLatin1String( "ALT+" ) ) )
        {
            alt = true;
            key.remove( 0, 4 );
        }
        else if ( key.startsWith( QLatin1String( "META+" ) ) )
        {
            meta = true;
            key.remove( 0, 5 );
        }
        else
        {
            break;
        }
    }

    QStringList parts;
    if ( ctrl )
        parts << QStringLiteral( "CTRL" );
    if ( shift )
        parts << QStringLiteral( "SHIFT" );
    if ( alt )
        parts << QStringLiteral( "ALT" );
    if ( meta )
        parts << QStringLiteral( "META" );
    parts << key;
    return parts.join( QLatin1Char( '+' ) );
}

QString normalizeStandardSequence( const QString &name )
{
    static const QMap<QString, QString> standardSequences = {
        { QStringLiteral( "New" ), QStringLiteral( "Ctrl+N" ) },
        { QStringLiteral( "Open" ), QStringLiteral( "Ctrl+O" ) },
        { QStringLiteral( "Save" ), QStringLiteral( "Ctrl+S" ) },
        { QStringLiteral( "Quit" ), QStringLiteral( "Ctrl+Q" ) },
        { QStringLiteral( "Undo" ), QStringLiteral( "Ctrl+Z" ) },
        { QStringLiteral( "Redo" ), QStringLiteral( "Ctrl+Shift+Z" ) },
        { QStringLiteral( "Cut" ), QStringLiteral( "Ctrl+X" ) },
        { QStringLiteral( "Copy" ), QStringLiteral( "Ctrl+C" ) },
        { QStringLiteral( "Paste" ), QStringLiteral( "Ctrl+V" ) },
        { QStringLiteral( "Delete" ), QStringLiteral( "Delete" ) },
        { QStringLiteral( "ZoomIn" ), QStringLiteral( "Ctrl++" ) },
        { QStringLiteral( "ZoomOut" ), QStringLiteral( "Ctrl+-" ) },
    };
    const auto it = standardSequences.constFind( name );
    if ( it != standardSequences.constEnd() )
        return normalizeSequenceText( it.value() );
    return QStringLiteral( "std:%1" ).arg( name );
}

QVector<SequenceUse> collectSequenceUses( const QString &source )
{
    QVector<SequenceUse> uses;
    const QStringList lines = source.split( QLatin1Char( '\n' ) );

    static const QRegularExpression stringLit(
        QStringLiteral( "QKeySequence\\(\\s*(?:QStringLiteral\\(\\s*)?\"([^\"]+)\"" ) );
    // Standard sequences: QKeySequence::New / Open / Save / Quit / Undo / ...
    static const QRegularExpression stdLit(
        QStringLiteral( "QKeySequence::([A-Za-z]+)" ) );
    // Enum-form bindings (review A4): QKeySequence(Qt::CTRL | Qt::Key_F1).
    static const QRegularExpression enumLit(
        QStringLiteral( "Qt::(CTRL|SHIFT|ALT|META)\\s*\\|\\s*Qt::Key_([A-Za-z0-9_]+)" ) );

    for ( int i = 0; i < lines.size(); ++i )
    {
        auto m = stringLit.globalMatch( lines.at( i ) );
        while ( m.hasNext() )
        {
            uses.append( { normalizeSequenceText( m.next().captured( 1 ) ), i + 1 } );
        }
        m = stdLit.globalMatch( lines.at( i ) );
        while ( m.hasNext() )
        {
            uses.append( { normalizeStandardSequence( m.next().captured( 1 ) ), i + 1 } );
        }
        // Enum-form bindings (review A4): previously invisible to every
        // conflict scan. Normalized "CTRL+F1" spelling so cross-form
        // duplicates compare equal.
        m = enumLit.globalMatch( lines.at( i ) );
        while ( m.hasNext() )
        {
            const QRegularExpressionMatch match = m.next();
            const QString mods = match.captured( 1 );
            const QString key = match.captured( 2 );
            const QString word = mods.at( 0 ).toUpper() + mods.mid( 1 ).toLower();
            uses.append( { QStringLiteral( "%1+%2" ).arg( word, key ).toUpper(), i + 1 } );
        }
    }
    return uses;
}

/// Receiver variable of a direct `receiver->call(...)` statement, or empty
/// when the receiver is a complex expression. Empty is deliberately
/// fail-closed for tooltip honesty: an opaque receiver cannot prove that a
/// shortcut was bound to the widget making the claim.
QString receiverForCall( const QString &statement, const QString &call )
{
    const QRegularExpression re(
        QStringLiteral( "\\b([A-Za-z_][A-Za-z0-9_]*)\\s*->\\s*%1\\s*\\(" )
            .arg( QRegularExpression::escape( call ) ) );
    const QRegularExpressionMatch match = re.match( statement );
    return match.hasMatch() ? match.captured( 1 ) : QString();
}

/// Simple `member = local` pointer aliases visible in the semicolon-split
/// statement stream. This is intentionally narrow: it covers the shell's
/// member-cache pattern without pretending to be a C++ dataflow analysis.
QMap<QString, QString> simplePointerAliases( const QStringList &statements )
{
    QMap<QString, QString> aliases;
    static const QRegularExpression assignment(
        QStringLiteral( "^\\s*([A-Za-z_][A-Za-z0-9_]*)\\s*=\\s*([A-Za-z_][A-Za-z0-9_]*)\\s*$" ) );
    for ( const QString &statement : statements )
    {
        const QRegularExpressionMatch match = assignment.match( statement );
        if ( match.hasMatch() )
            aliases.insert( match.captured( 1 ), match.captured( 2 ) );
    }
    return aliases;
}

QString canonicalReceiver( QString receiver, const QMap<QString, QString> &aliases )
{
    QSet<QString> seen;
    while ( aliases.contains( receiver ) && !seen.contains( receiver ) )
    {
        seen.insert( receiver );
        receiver = aliases.value( receiver );
    }
    return receiver;
}

/// Normalize every explicit QKeySequence spelling in one statement to the
/// scanner's uppercase CTRL+KEY form. This covers both string literals
/// (`"Ctrl+Shift+2"`, with or without QStringLiteral) and enum arithmetic
/// (`Qt::CTRL | Qt::Key_F1`), so neither spelling is invisible to the gate.
QSet<QString> shortcutSequencesInStatement( const QString &statement )
{
    QSet<QString> sequences;
    if ( !statement.contains( QLatin1String( "QKeySequence" ) ) )
        return sequences;

    static const QRegularExpression stringLit(
        QStringLiteral( "QKeySequence\\s*\\(\\s*(?:QStringLiteral\\s*\\(\\s*)?\"([^\"]+)\"" ) );
    QRegularExpressionMatchIterator it = stringLit.globalMatch( statement );
    while ( it.hasNext() )
        sequences.insert( normalizeSequenceText( it.next().captured( 1 ) ) );

    static const QRegularExpression keyEnum(
        QStringLiteral( "Qt::Key_([A-Za-z0-9_]+)" ) );
    const QRegularExpressionMatch keyMatch = keyEnum.match( statement );
    if ( keyMatch.hasMatch() )
    {
        static const QRegularExpression modifierRe(
            QStringLiteral( "Qt::(CTRL|SHIFT|ALT|META)" ) );
        QStringList parts;
        QRegularExpressionMatchIterator modIt =
            modifierRe.globalMatch( statement.left( keyMatch.capturedStart() ) );
        while ( modIt.hasNext() )
            parts << modIt.next().captured( 1 );
        parts << keyMatch.captured( 1 );
        sequences.insert( normalizeSequenceText( parts.join( QLatin1Char( '+' ) ) ) );
    }
    return sequences;
}

/// True when a parenthesized tooltip sequence is bound through setShortcut on
/// the SAME logical receiver. Same-logical means the direct receiver after
/// resolving the shell's simple member aliases (`m_collapseBtn = collapseBtn`),
/// not merely "some widget in this file".
bool tooltipClaimIsBound( const QStringList &statements, int tooltipStatementIndex,
                          const QString &claimedSequence )
{
    const QString tooltipStatement = statements.at( tooltipStatementIndex );
    const QString tooltipReceiver = receiverForCall( tooltipStatement, QStringLiteral( "setToolTip" ) );
    if ( tooltipReceiver.isEmpty() )
        return false;

    const QMap<QString, QString> aliases = simplePointerAliases( statements );
    const QString wanted = canonicalReceiver( tooltipReceiver, aliases );
    const QString normalizedClaim = normalizeSequenceText( claimedSequence );

    for ( const QString &candidate : statements )
    {
        if ( !candidate.contains( QLatin1String( "setShortcut" ) ) )
            continue;
        const QString bindingReceiver = receiverForCall( candidate, QStringLiteral( "setShortcut" ) );
        if ( bindingReceiver.isEmpty()
             || canonicalReceiver( bindingReceiver, aliases ) != wanted )
            continue;
        if ( shortcutSequencesInStatement( candidate ).contains( normalizedClaim ) )
            return true;
    }
    return false;
}

} // namespace

TEST_CASE( "Shortcuts: scanner canonicalizes standard, literal, and enum forms",
           "[ux4][shortcuts][a11y]" )
{
    const QVector<SequenceUse> uses = collectSequenceUses( QStringLiteral(
        "a.setShortcut( QKeySequence::New );\n"
        "b.setShortcut( QKeySequence( QStringLiteral( \"Ctrl+N\" ) ) );\n"
        "c.setShortcut( QKeySequence( Qt::CTRL | Qt::Key_N ) );\n" ) );
    REQUIRE( uses.size() == 3 );
    CHECK( uses[0].sequence == QStringLiteral( "CTRL+N" ) );
    CHECK( uses[1].sequence == uses[0].sequence );
    CHECK( uses[2].sequence == uses[0].sequence );
}

TEST_CASE( "Shortcuts: tooltip backing requires the same receiver and understands literals",
           "[ux4][shortcuts][a11y]" )
{
    const QString source = QStringLiteral(
        "collapseBtn->setToolTip(tr(\"Collapse (Ctrl+F1)\"));\n"
        "collapseBtn->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_F1));\n"
        "otherBtn->setShortcut(QKeySequence(QStringLiteral(\"Ctrl+F1\")));\n"
        "m_collapseBtn = collapseBtn;\n"
        "m_collapseBtn->setToolTip(tr(\"Collapse (Ctrl+F1)\"));\n"
        "action->setToolTip(tr(\"Zoom (Ctrl+Shift+2)\"));\n"
        "action->setShortcut(QKeySequence(\"Ctrl+Shift+2\"));\n"
        "unbound->setToolTip(tr(\"Zoom (Ctrl+Shift+2)\"));\n" );
    const QStringList statements = source.split( QLatin1Char( ';' ) );

    // Direct enum binding on the same object.
    CHECK( tooltipClaimIsBound( statements, 0, QStringLiteral( "Ctrl+F1" ) ) );
    // Member-alias binding on the same logical object.
    CHECK( tooltipClaimIsBound( statements, 4, QStringLiteral( "Ctrl+F1" ) ) );
    // Plain string-literal binding, with no Key_X token for the old scanner.
    CHECK( tooltipClaimIsBound( statements, 5, QStringLiteral( "Ctrl+Shift+2" ) ) );
    // Another object's identical shortcut must not back this tooltip.
    CHECK_FALSE( tooltipClaimIsBound( statements, 7, QStringLiteral( "Ctrl+Shift+2" ) ) );
}

TEST_CASE( "Shortcuts: no duplicate key sequences in the shell action host",
           "[ux4][shortcuts][a11y]" )
{
    const QStringList files = {
        QStringLiteral( "src/app/main_window_menus.cpp" ),
        QStringLiteral( "src/app/workbench/command_defs.cpp" ),
        QStringLiteral( "src/app/main_window_workbench.cpp" ),
    };

    for ( const QString &relPath : files )
    {
        DYNAMIC_SECTION( "Scanning " << relPath.toStdString() )
        {
            const QString source = readSource( relPath );
            REQUIRE_FALSE( source.isEmpty() );

            const QVector<SequenceUse> uses = collectSequenceUses( source );

            // Explicit whitelist (documented decisions): line-specific duplicates the
            // team accepts. Keep this list empty in the ideal case.
            static const QSet<int> whitelistedLines = {};

            QMap<QString, int> firstUse;
            QStringList conflicts;
            for ( const SequenceUse &use : uses )
            {
                if ( whitelistedLines.contains( use.line ) )
                    continue;
                if ( firstUse.contains( use.sequence ) )
                {
                    conflicts << QStringLiteral( "%1 claimed at lines %2 and %3 in %4" )
                                     .arg( use.sequence )
                                     .arg( firstUse.value( use.sequence ) )
                                     .arg( use.line )
                                     .arg( relPath );
                }
                else
                {
                    firstUse.insert( use.sequence, use.line );
                }
            }

            INFO( conflicts.join( QStringLiteral( "; " ) ).toStdString() );
            // UX 4.0 baseline: each file declares each binding once.
            REQUIRE( conflicts.isEmpty() );
        }
    }
}

// ── Workbench 6.0 Milestone D: conflict scans cover every command source
// (#795) — the hidden menu host is no longer the only place shortcuts are
// declared; the registry definitions and the workbench/ribbon wiring each
// own bindings too. Each source must be internally duplicate-free; the
// registry itself enforces cross-command uniqueness at registration
// (test_command_registry pins that primitive).
TEST_CASE( "Shortcuts: no duplicate key sequences in any command source",
           "[ux6][shortcuts][a11y]" )
{
    static const QStringList commandSources = {
        QStringLiteral( "src/app/main_window_menus.cpp" ),
        QStringLiteral( "src/app/workbench/command_defs.cpp" ),
        QStringLiteral( "src/app/main_window_workbench.cpp" ),
        QStringLiteral( "src/app/shell/ribbon_controller.cpp" ),
        QStringLiteral( "src/app/layer_tree_menu.cpp" ),
    };

    for ( const QString &relative : commandSources )
    {
        const QString source = readSource( relative );
        REQUIRE_FALSE( source.isEmpty() );

        const QVector<SequenceUse> uses = collectSequenceUses( source );

        static const QSet<int> whitelistedLines = {};
        QMap<QString, int> firstUse;
        QStringList conflicts;
        for ( const SequenceUse &use : uses )
        {
            if ( whitelistedLines.contains( use.line ) )
                continue;
            if ( firstUse.contains( use.sequence ) )
            {
                conflicts << QStringLiteral( "%1: %2 claimed at lines %3 and %4" )
                                 .arg( relative )
                                 .arg( use.sequence )
                                 .arg( firstUse.value( use.sequence ) )
                                 .arg( use.line );
            }
            else
            {
                firstUse.insert( use.sequence, use.line );
            }
        }

        INFO( conflicts.join( QStringLiteral( "; " ) ).toStdString() );
        CAPTURE( relative.toStdString() );
        REQUIRE( conflicts.isEmpty() );
    }
}

// ── Workbench 9.0 M2: cross-source shortcut ownership (F1 gate) ────────────
// The per-file scans above cannot see ACROSS files: Workbench 8.x shipped
// with main_window_menus.cpp and command_defs.cpp both claiming
// New/Open/Save/Quit/ZoomIn/ZoomOut/Ctrl+E/… — the registry's canonical
// binding record was a lie while the menu's raw QAction actually owned the
// shortcut. The union over all command sources must be duplicate-free too.
TEST_CASE( "Shortcuts: no key sequence claimed by two different command sources",
           "[m2][shortcuts][authority]" )
{
    static const QStringList commandSources = {
        QStringLiteral( "src/app/main_window_menus.cpp" ),
        QStringLiteral( "src/app/workbench/command_defs.cpp" ),
        QStringLiteral( "src/app/main_window_workbench.cpp" ),
        QStringLiteral( "src/app/shell/ribbon_controller.cpp" ),
        QStringLiteral( "src/app/layer_tree_menu.cpp" ),
    };

    struct Claim
    {
        QString source;
        int line;
    };
    QMap<QString, Claim> firstClaim;
    QStringList conflicts;
    for ( const QString &relative : commandSources )
    {
        const QString source = readSource( relative );
        REQUIRE_FALSE( source.isEmpty() );
        const QVector<SequenceUse> uses = collectSequenceUses( source );
        for ( const SequenceUse &use : uses )
        {
            if ( firstClaim.contains( use.sequence ) &&
                 firstClaim.value( use.sequence ).source != relative )
            {
                conflicts << QStringLiteral( "%1 claimed in %2:%3 and %4:%5" )
                                 .arg( use.sequence )
                                 .arg( firstClaim.value( use.sequence ).source )
                                 .arg( firstClaim.value( use.sequence ).line )
                                 .arg( relative )
                                 .arg( use.line );
            }
            else if ( !firstClaim.contains( use.sequence ) )
            {
                firstClaim.insert( use.sequence, { relative, use.line } );
            }
        }
    }
    INFO( conflicts.join( QStringLiteral( "; " ) ).toStdString() );
    REQUIRE( conflicts.isEmpty() );
}

// ── Workbench 9.0 M2: tooltips must not advertise unbound shortcuts ────────
// #882 residual shape: an action tooltip says "(Ctrl+O)" while the action
// never gets that binding — the user follows the hint and the *project*
// shortcut fires instead. The backing must be the same sequence on the SAME
// logical receiver (member aliases such as m_collapseBtn = collapseBtn
// included); an identical shortcut on any unrelated widget is not evidence.
TEST_CASE( "Shortcuts: tooltip shortcut claims are bound on the same receiver",
           "[m2][shortcuts][honesty]" )
{
    static const QStringList uiSources = {
        QStringLiteral( "src/app/workflow/pipeline_editor_dock.cpp" ),
        QStringLiteral( "src/app/shell/ribbon_controller.cpp" ),
        QStringLiteral( "src/app/main_window_menus.cpp" ),
        QStringLiteral( "src/app/layer_tree_menu.cpp" ),
    };
    static const QRegularExpression tooltipClaim(
        QStringLiteral( "setToolTip\\([^;]*\\(\\s*(Ctrl\\+[^)\"']+)\\)" ) );

    for ( const QString &relative : uiSources )
    {
        const QString source = readSource( relative );
        REQUIRE_FALSE( source.isEmpty() );
        const QStringList statements = source.split( QLatin1Char( ';' ) );
        for ( int i = 0; i < statements.size(); ++i )
        {
            const QString statement = statements.at( i );
            if ( !statement.contains( QLatin1String( "setToolTip" ) ) )
                continue;
            const QRegularExpressionMatch match = tooltipClaim.match( statement );
            if ( !match.hasMatch() )
                continue;
            INFO( QStringLiteral( "%1 statement #%2 claims '%3'" )
                      .arg( relative )
                      .arg( i )
                      .arg( match.captured( 1 ) )
                      .toStdString() );
            CHECK( tooltipClaimIsBound( statements, i, match.captured( 1 ) ) );
        }
    }
}
