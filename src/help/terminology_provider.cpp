/***************************************************************************
 * terminology_provider.cpp — unified RS glossary loader (D6)
 ***************************************************************************/
#include "help/terminology_provider.h"

#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

#include <json/json.h>

namespace sicnu::help
{

namespace
{

const char *kGlossaryResource = ":/terms/rs_glossary.json";

const char *const kCategories[] = {
    "radiometric", "atmospheric", "geometric", "spectral",
    "SAR",         "terrain",     "temporal",  "classification",
    "change",      "cartography", "OBIA",      "hyperspectral",
};

bool categoryKnown( const QString &category )
{
    for ( const char *c : kCategories )
        if ( category == QLatin1String( c ) )
            return true;
    return false;
}

QString slugify( const QString &en )
{
    QString lowered = en.toLower();
    QString out;
    out.reserve( lowered.size() );
    for ( const QChar &ch : lowered )
        out.append( ( ch >= 'a' && ch <= 'z' ) || ( ch >= '0' && ch <= '9' ) ? ch : QLatin1Char( '_' ) );
    static const QRegularExpression repeats( QStringLiteral( "_{2,}" ) );
    out = repeats.match( out ).hasMatch() ? QString( out ).replace( repeats, QStringLiteral( "_" ) ) : out;
    while ( out.startsWith( QLatin1Char( '_' ) ) )
        out.remove( 0, 1 );
    while ( out.endsWith( QLatin1Char( '_' ) ) )
        out.chop( 1 );
    return out;
}

// (review #1447) typed access: asCString() throws Json::LogicError on
// non-string values. A present-but-mistyped field is reported and read as
// missing (the caller's emptiness checks then reject the entry) instead of
// aborting the whole load.
QString readStringMember( const Json::Value &entry, const char *key, const QString &where,
                          QStringList &errors )
{
    const Json::Value &field = entry[key];
    if ( field.isNull() )
        return QString();
    if ( !field.isString() )
    {
        errors << QStringLiteral( "%1: '%2' must be a string" ).arg( where, QLatin1String( key ) );
        return QString();
    }
    // asString(), not asCString(): glossary strings may embed NULs, which
    // the c_str() view would silently truncate.
    const std::string raw = field.asString();
    return QString::fromUtf8( raw.c_str(), static_cast<int>( raw.size() ) );
}

} // namespace

QString termDescriptorId( const QString &en )
{
    return QStringLiteral( "concept.term.%1" ).arg( slugify( en ) );
}

TerminologyProvider::LoadResult TerminologyProvider::loadFromJson( const QByteArray &text,
                                                                   const QString &context )
{
    LoadResult result;
    Json::Value root;
    Json::CharReaderBuilder builder;
    builder[ "collectComments" ] = false;
    // (review #1447 discipline, matches HelpContentStore::loadJsonFile) the
    // glossary shape is array → entry → flat payload (depth ≤ 4), so a small
    // recursion bound still accepts everything real while hostile deep
    // nesting cannot eat stack. jsoncpp signals a stackLimit violation by
    // THROWING (Json::LogicError), so the parse must be guarded to surface
    // it as a typed load error instead of escaping this boundary —
    // composeHelpSystem calls loadFromResources on the startup path.
    builder[ "stackLimit" ] = 64;
    builder[ "failIfExtra" ] = true;
    builder[ "rejectDupKeys" ] = true;
    std::string jsonErrors;
    {
        const std::string raw = std::string( text.constData(), static_cast<size_t>( text.size() ) );
        std::istringstream stream( raw );
        try
        {
            if ( !Json::parseFromStream( builder, stream, &root, &jsonErrors ) )
            {
                result.errors << QStringLiteral( "%1: JSON parse error: %2" )
                                     .arg( context, QString::fromStdString( jsonErrors ) );
                return result;
            }
        }
        catch ( const std::exception &e )
        {
            result.errors << QStringLiteral( "%1: JSON parse error: %2" )
                                 .arg( context, QString::fromUtf8( e.what() ) );
            return result;
        }
    }
    if ( !root.isArray() )
    {
        result.errors << QStringLiteral( "%1: glossary root must be an array" ).arg( context );
        return result;
    }

    for ( unsigned int i = 0; i < root.size(); ++i )
    {
        const Json::Value &entry = root[ i ];
        const QString where = QStringLiteral( "%1[%2]" ).arg( context ).arg( i );
        if ( !entry.isObject() )
        {
            result.errors << QStringLiteral( "%1: entry is not an object" ).arg( where );
            continue;
        }
        TermEntry term;
        term.en = readStringMember( entry, "en", where, result.errors );
        term.zh = readStringMember( entry, "zh", where, result.errors );
        term.definitionZh = readStringMember( entry, "definition_zh", where, result.errors );
        term.category = readStringMember( entry, "category", where, result.errors );
        const auto readStringList = [&]( const char *key, QStringList &out ) {
            const Json::Value list = entry.get( key, Json::nullValue );
            if ( list.isNull() )
                return;
            if ( !list.isArray() )
            {
                result.errors << QStringLiteral( "%1: '%2' must be an array of strings" )
                                     .arg( where, QLatin1String( key ) );
                return;
            }
            for ( const Json::Value &value : list )
            {
                if ( !value.isString() || value.asString().empty() )
                {
                    result.errors << QStringLiteral( "%1: '%2' entries must be non-empty strings" )
                                         .arg( where, QLatin1String( key ) );
                    continue;
                }
                out << QString::fromStdString( value.asString() );
            }
        };
        readStringList( "alias", term.aliases );
        readStringList( "related", term.related );

        if ( term.en.isEmpty() || term.zh.isEmpty() || term.definitionZh.isEmpty() )
        {
            result.errors << QStringLiteral( "%1: en/zh/definition_zh must be non-empty" ).arg( where );
            continue;
        }
        if ( !categoryKnown( term.category ) )
        {
            result.errors << QStringLiteral( "%1: unknown category '%2'" ).arg( where, term.category );
            continue;
        }
        result.terms.append( term );
    }

    // Duplicate en keys remain a hard glossary bug even when the colliding
    // spelling is the canonical key itself.
    QHash<QString, int> seenEn;
    for ( const TermEntry &term : result.terms )
    {
        const QString key = term.en.toLower();
        if ( seenEn.contains( key ) )
            result.errors << QStringLiteral( "%1: duplicate en term '%2'" ).arg( context, term.en );
        else
            seenEn.insert( key, 1 );
    }

    // Lookup-key collisions are glossary bugs: an alias/zh spelling must never
    // silently re-point lookup at another term.
    QHash<QString, QString> seenKeys;
    for ( const TermEntry &term : result.terms )
    {
        QStringList keys;
        keys << term.en << term.zh;
        keys += term.aliases;
        for ( const QString &key : keys )
        {
            const QString lowered = key.toLower();
            if ( lowered.isEmpty() )
                continue;
            const QString owner = seenKeys.value( lowered );
            if ( !owner.isEmpty() && owner != term.en )
                result.errors << QStringLiteral( "%1: terminology lookup key '%2' conflicts between '%3' and '%4'" )
                                     .arg( context, key, owner, term.en );
            else if ( owner.isEmpty() )
                seenKeys.insert( lowered, term.en );
        }
    }
    return result;
}

TerminologyProvider::LoadResult TerminologyProvider::loadFromFile( const QString &path )
{
    QFile file( path );
    LoadResult result;
    if ( !file.open( QIODevice::ReadOnly ) )
    {
        result.errors << QStringLiteral( "cannot open glossary file: %1" ).arg( path );
        return result;
    }
    // #2862 (R1-F06): bounded read — 1 MiB covers the largest committed
    // glossary (~86 KB) with headroom.
    constexpr qint64 kMaxGlossaryBytes = 1024 * 1024;
    if ( file.size() > kMaxGlossaryBytes )
    {
        result.errors << QStringLiteral( "%1 exceeds the 1 MiB glossary bound" ).arg( path );
        return result;
    }
    return loadFromJson( file.readAll(), path );
}

TerminologyProvider::LoadResult TerminologyProvider::loadFromResources()
{
    QFile file{ QString::fromUtf8( kGlossaryResource ) };
    LoadResult result;
    if ( !file.open( QIODevice::ReadOnly ) )
    {
        result.errors << QStringLiteral( "cannot open embedded glossary resource: %1" )
                             .arg( QString::fromUtf8( kGlossaryResource ) );
        return result;
    }
    return loadFromJson( file.readAll(), QLatin1String( kGlossaryResource ) );
}

void TerminologyProvider::appendDescriptors( const QVector<TermEntry> &terms,
                                             HelpRegistry &out, QStringList *errors )
{
    // id → en map for related[] resolution; slug dedup keeps ids unique.
    QHash<QString, QString> idByEnLower;
    QVector<QString> assignedIds;
    assignedIds.reserve( terms.size() );
    {
        QSet<QString> used;
        for ( const TermEntry &term : terms )
        {
            QString id = termDescriptorId( term.en );
            QString base = id;
            int n = 2;
            while ( used.contains( id ) )
                id = QStringLiteral( "%1_%2" ).arg( base ).arg( n++ );
            used.insert( id );
            assignedIds.push_back( id );
            if ( !idByEnLower.contains( term.en.toLower() ) )
                idByEnLower.insert( term.en.toLower(), id );
        }
    }

    for ( int i = 0; i < terms.size(); ++i )
    {
        const TermEntry &term = terms[ i ];
        HelpDescriptor d;
        // Each entry receives its unique dedup-suffixed id computed above,
        // preventing duplicate en/slug entries from overwriting each other (#1465).
        d.id = assignedIds[ i ];
        d.kind = HelpKind::Concept;
        d.title = QStringLiteral( "%1（%2）" ).arg( term.zh, term.en );
        // #1639: summary shares the ≤kHelpSummaryMaxChars bound with every
        // other summary producer, and the cut must not strand a surrogate.
        d.summary = truncateSummary( term.definitionZh );
        d.category = QStringLiteral( "术语表" );
        d.keywords << term.en << term.zh << term.aliases;
        for ( const QString &rel : term.related )
        {
            const QString relatedId = idByEnLower.value( rel.toLower() );
            if ( relatedId.isEmpty() )
            {
                if ( errors )
                    *errors << QStringLiteral( "term '%1': related '%2' does not resolve" )
                                       .arg( term.en, rel );
                continue;
            }
            if ( relatedId != d.id )
                d.relatedIds << relatedId;
        }

        QString error;
        if ( !out.upsertDescriptor( d, &error ) && errors )
            *errors << QStringLiteral( "term '%1': %2" ).arg( term.en, error );
    }
}

TerminologyProvider::TerminologyProvider( QVector<TermEntry> terms )
    : m_terms( terms )
{
    std::sort( m_terms.begin(), m_terms.end(),
               []( const TermEntry &a, const TermEntry &b ) { return a.en < b.en; } );
    reindex();
}

void TerminologyProvider::reindex()
{
    m_index.clear();
    for ( int i = 0; i < m_terms.size(); ++i )
    {
        const TermEntry &term = m_terms[ i ];
        if ( !m_index.contains( term.en.toLower() ) )
            m_index.insert( term.en.toLower(), i );
        if ( !m_index.contains( term.zh.toLower() ) )
            m_index.insert( term.zh.toLower(), i );
        for ( const QString &alias : term.aliases )
            if ( !m_index.contains( alias.toLower() ) )
                m_index.insert( alias.toLower(), i );
    }
}

const TermEntry *TerminologyProvider::lookup( const QString &text ) const
{
    const int row = m_index.value( text.trimmed().toLower(), -1 );
    return row >= 0 ? &m_terms[ row ] : nullptr;
}

} // namespace sicnu::help
