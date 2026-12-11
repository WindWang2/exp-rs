// study_report_export.cpp — One-click academic report generation.
#include "study_report_export.h"

#include <QBuffer>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonObject>
#include <QSaveFile>
#include <QTextStream>

#include <cmath>

namespace sicnu::study
{

namespace
{

QString escapeLatex( const QString &input )
{
    // Single pass: replacements must not re-escape characters introduced by an
    // earlier replacement (e.g. the braces of \textbackslash{}).
    QString out;
    out.reserve( input.size() + 8 );
    for ( const QChar ch : input )
    {
        switch ( ch.unicode() )
        {
        case '\\':
            out += QStringLiteral( "\\textbackslash{}" );
            break;
        case '&':
            out += QStringLiteral( "\\&" );
            break;
        case '%':
            out += QStringLiteral( "\\%" );
            break;
        case '$':
            out += QStringLiteral( "\\$" );
            break;
        case '#':
            out += QStringLiteral( "\\#" );
            break;
        case '_':
            out += QStringLiteral( "\\_" );
            break;
        case '{':
            out += QStringLiteral( "\\{" );
            break;
        case '}':
            out += QStringLiteral( "\\}" );
            break;
        case '~':
            out += QStringLiteral( "\\textasciitilde{}" );
            break;
        case '^':
            out += QStringLiteral( "\\textasciicircum{}" );
            break;
        default:
            out += ch;
            break;
        }
    }
    return out;
}

QString escapeYaml( const QString &input )
{
    QString out = input;
    out.replace( QLatin1Char( '"' ), QStringLiteral( "\\\"" ) );
    return out;
}

QString formatMetricValue( double v )
{
    if ( std::isnan( v ) )
        return QStringLiteral( "NaN" );
    if ( std::isinf( v ) )
        return v > 0 ? QStringLiteral( "+Inf" ) : QStringLiteral( "-Inf" );
    return QString::number( v, 'g', 6 );
}

QString formatMetricEntry( const QString &key, const QJsonValue &val, bool latex )
{
    const QString formattedKey = latex ? escapeLatex( key ) : key;
    if ( val.isDouble() )
        return QStringLiteral( "%1=%2" ).arg( formattedKey, formatMetricValue( val.toDouble() ) );
    if ( val.isObject() )
    {
        const QJsonObject obj = val.toObject();
        const QJsonValue meanVal = obj.value( QStringLiteral( "mean" ) );
        if ( meanVal.isDouble() )
        {
            const QString meanStr = formatMetricValue( meanVal.toDouble() );
            const QJsonValue stdVal = obj.value( QStringLiteral( "population_std_dev" ) );
            const double runCount = obj.value( QStringLiteral( "run_count" ) ).toDouble( 1.0 );
            if ( stdVal.isDouble() && runCount > 1.0 )
            {
                const QString stdStr = formatMetricValue( stdVal.toDouble() );
                if ( latex )
                    return QStringLiteral( "%1=%2 ($\\pm$%3)" ).arg( formattedKey, meanStr, stdStr );
                return QStringLiteral( "%1=%2 (+/-%3)" ).arg( formattedKey, meanStr, stdStr );
            }
            return QStringLiteral( "%1=%2" ).arg( formattedKey, meanStr );
        }
    }
    return QString();
}

QStringList collectTextLines( const StudyReport &report )
{
    QStringList lines;
    lines << QStringLiteral( "Experiment Report: %1" ).arg( report.experimentId );
    lines << QStringLiteral( "Generated: %1" )
                 .arg( report.generatedAtUtc.toString( Qt::ISODate ) );
    lines << QStringLiteral( "" );
    lines << QStringLiteral( "1. Run Status" );
    lines << QStringLiteral( "Recorded: %1 | Failed: %2 | Cancelled: %3 | Missing: %4" )
                 .arg( report.recordedCount )
                 .arg( report.failedCount )
                 .arg( report.cancelledCount )
                 .arg( report.missingCount );
    lines << QStringLiteral( "" );
    lines << QStringLiteral( "2. Execution Runs" );
    if ( report.runTable.isEmpty() )
    {
        lines << QStringLiteral( "No execution runs recorded." );
    }
    else
    {
        for ( const StudyRunRow &row : report.runTable )
        {
            QStringList metricPairs;
            for ( auto it = row.metrics.constBegin(); it != row.metrics.constEnd(); ++it )
            {
                const QString entry = formatMetricEntry( it.key(), it.value(), false );
                if ( !entry.isEmpty() )
                    metricPairs << entry;
            }
            lines << QStringLiteral( "- %1 | rep %2 | %3 | seed %4 | %5" )
                         .arg( row.pointId )
                         .arg( row.replicateIndex )
                         .arg( row.status )
                         .arg( row.seed )
                         .arg( metricPairs.join( QStringLiteral( ", " ) ) );
        }
    }
    lines << QStringLiteral( "" );
    lines << QStringLiteral( "3. Trend Analysis" );
    if ( report.narrative.isEmpty() )
    {
        lines << QStringLiteral( "No significant trends detected." );
    }
    else
    {
        for ( const TrendTriple &t : report.narrative )
        {
            lines << QStringLiteral( "- Parameter %1 vs Metric %2 (%3): %4" )
                         .arg( t.parameterPath, t.metricName, t.trend, t.observation );
        }
    }
    if ( !report.paretoPointIds.isEmpty() )
    {
        lines << QStringLiteral( "" );
        lines << QStringLiteral( "4. Pareto Front" );
        for ( const QString &pid : report.paretoPointIds )
            lines << QStringLiteral( "- %1" ).arg( pid );
    }
    return lines;
}

bool writeAtomicBytes( const QString &outputPath, const QByteArray &bytes, QString *errorMessage )
{
    QSaveFile file( outputPath );
    if ( !file.open( QIODevice::WriteOnly ) )
    {
        if ( errorMessage )
            *errorMessage = QStringLiteral( "Cannot open %1 for writing: %2" )
                                .arg( outputPath, file.errorString() );
        return false;
    }
    const qint64 written = file.write( bytes );
    if ( written != bytes.size() )
    {
        file.cancelWriting();
        if ( errorMessage )
            *errorMessage = QStringLiteral( "Failed to write %1: %2" )
                                .arg( outputPath, file.errorString() );
        return false;
    }
    if ( !file.commit() )
    {
        if ( errorMessage )
            *errorMessage = QStringLiteral( "Failed to commit %1: %2" )
                                .arg( outputPath, file.errorString() );
        return false;
    }
    return true;
}

} // namespace

QString renderStudyReportMarkdown( const StudyReport &report )
{
    QString out;
    QTextStream ts( &out );

    ts << "---\n";
    ts << "title: \"Experiment Report: " << escapeYaml( report.experimentId ) << "\"\n";
    ts << "study_id: \"" << escapeYaml( report.studyId ) << "\"\n";
    ts << "algorithm: \"" << escapeYaml( report.algorithmId ) << "\"\n";
    ts << "date: \"" << report.generatedAtUtc.toString( Qt::ISODate ) << "\"\n";
    ts << "document_type: \"sicnu.studyreport.v1\"\n";
    ts << "---\n\n";

    ts << "# Experiment Report\n\n";
    ts << "**Study ID:** `" << report.studyId << "`  \n";
    ts << "**Algorithm:** `" << report.algorithmId << "`  \n";
    ts << "**Strategy:** `" << report.strategy << "`  \n\n";

    ts << "## 1. Run Status\n\n";
    ts << "| Status | Count |\n";
    ts << "| :--- | :--- |\n";
    ts << "| Recorded | " << report.recordedCount << " |\n";
    ts << "| Failed | " << report.failedCount << " |\n";
    ts << "| Cancelled | " << report.cancelledCount << " |\n";
    ts << "| Missing | " << report.missingCount << " |\n\n";

    ts << "## 2. Execution Runs\n\n";
    ts << "| Point ID | Replicate | Status | Seed | Metrics |\n";
    ts << "| :--- | :--- | :--- | :--- | :--- |\n";
    for ( const StudyRunRow &row : report.runTable )
    {
        QStringList metricPairs;
        for ( auto it = row.metrics.constBegin(); it != row.metrics.constEnd(); ++it )
        {
            const QString entry = formatMetricEntry( it.key(), it.value(), false );
            if ( !entry.isEmpty() )
                metricPairs << entry;
        }
        ts << "| `" << row.pointId << "` | " << row.replicateIndex << " | " << row.status
           << " | " << row.seed << " | " << metricPairs.join( QStringLiteral( ", " ) ) << " |\n";
    }
    ts << "\n";

    ts << "## 3. Trend Analysis\n\n";
    if ( report.narrative.isEmpty() )
    {
        ts << "No significant trends detected.\n\n";
    }
    else
    {
        for ( const TrendTriple &t : report.narrative )
        {
            ts << "- **Parameter** `" << t.parameterPath << "` vs **Metric** `" << t.metricName
               << "` (" << t.trend << "): " << t.observation << "\n";
        }
        ts << "\n";
    }

    if ( !report.paretoPointIds.isEmpty() )
    {
        ts << "## 4. Pareto Front\n\n";
        ts << "The following points lie on the non-dominated Pareto front:\n\n";
        for ( const QString &pid : report.paretoPointIds )
            ts << "- `" << pid << "`\n";
        ts << "\n";
    }

    return out;
}

QString renderStudyReportLatex( const StudyReport &report )
{
    QString out;
    QTextStream ts( &out );

    ts << "\\documentclass[11pt,a4paper]{article}\n";
    ts << "\\usepackage[utf8]{inputenc}\n";
    ts << "\\usepackage[T1]{fontenc}\n";
    ts << "\\usepackage{geometry}\n";
    ts << "\\usepackage{array}\n";
    ts << "\\usepackage{booktabs}\n";
    ts << "\\usepackage{longtable}\n";
    ts << "\\usepackage{hyperref}\n";
    ts << "\\geometry{margin=1in}\n\n";

    ts << "\\title{Experiment Report: " << escapeLatex( report.experimentId ) << "}\n";
    ts << "\\author{SICNU GEO RS Automated Analysis}\n";
    ts << "\\date{" << escapeLatex( report.generatedAtUtc.toString( QStringLiteral( "yyyy-MM-dd" ) ) ) << "}\n\n";

    ts << "\\begin{document}\n";
    ts << "\\maketitle\n\n";

    ts << "\\section{Experiment Setup}\n";
    ts << "\\begin{itemize}\n";
    ts << "  \\item \\textbf{Study ID:} \\texttt{" << escapeLatex( report.studyId ) << "}\n";
    ts << "  \\item \\textbf{Algorithm:} \\texttt{" << escapeLatex( report.algorithmId ) << "}\n";
    ts << "  \\item \\textbf{Strategy:} \\texttt{" << escapeLatex( report.strategy ) << "}\n";
    ts << "\\end{itemize}\n\n";

    ts << "\\section{Run Status}\n";
    ts << "\\begin{center}\n";
    ts << "\\begin{tabular}{lr}\n";
    ts << "\\toprule\n";
    ts << "Status & Count \\\\\n";
    ts << "\\midrule\n";
    ts << "Recorded & " << report.recordedCount << " \\\\\n";
    ts << "Failed & " << report.failedCount << " \\\\\n";
    ts << "Cancelled & " << report.cancelledCount << " \\\\\n";
    ts << "Missing & " << report.missingCount << " \\\\\n";
    ts << "\\bottomrule\n";
    ts << "\\end{tabular}\n";
    ts << "\\end{center}\n\n";

    ts << "\\section{Execution Runs}\n";
    ts << "\\begin{longtable}{>{\\raggedright\\arraybackslash}p{0.24\\textwidth}rll>{\\raggedright\\arraybackslash}p{0.36\\textwidth}}\n";
    ts << "\\toprule\n";
    ts << "Point ID & Rep & Status & Seed & Metrics \\\\\n";
    ts << "\\midrule\n";
    ts << "\\endhead\n";
    for ( const StudyRunRow &row : report.runTable )
    {
        QStringList metricPairs;
        for ( auto it = row.metrics.constBegin(); it != row.metrics.constEnd(); ++it )
        {
            const QString entry = formatMetricEntry( it.key(), it.value(), true );
            if ( !entry.isEmpty() )
                metricPairs << entry;
        }
        ts << "\\texttt{" << escapeLatex( row.pointId ) << "} & " << row.replicateIndex
           << " & " << escapeLatex( row.status ) << " & " << row.seed << " & "
           << metricPairs.join( QStringLiteral( ", " ) ) << " \\\\\n";
    }
    ts << "\\bottomrule\n";
    ts << "\\end{longtable}\n\n";

    ts << "\\section{Trend Analysis}\n";
    if ( report.narrative.isEmpty() )
    {
        ts << "No significant trends detected.\n\n";
    }
    else
    {
        ts << "\\begin{itemize}\n";
        for ( const TrendTriple &t : report.narrative )
        {
            ts << "  \\item \\textbf{Parameter} \\texttt{" << escapeLatex( t.parameterPath )
               << "} vs \\textbf{Metric} \\texttt{" << escapeLatex( t.metricName )
               << "} (" << escapeLatex( t.trend ) << "): " << escapeLatex( t.observation ) << "\n";
        }
        ts << "\\end{itemize}\n\n";
    }

    if ( !report.paretoPointIds.isEmpty() )
    {
        ts << "\\section{Pareto Front}\n";
        ts << "The following points lie on the non-dominated Pareto front:\n";
        ts << "\\begin{itemize}\n";
        for ( const QString &pid : report.paretoPointIds )
            ts << "  \\item \\texttt{" << escapeLatex( pid ) << "}" << "\n";
        ts << "\\end{itemize}\n\n";
    }

    ts << "\\end{document}\n";
    return out;
}

QStringList wrapTextLines( const QStringList &rawLines, int maxChars )
{
    QStringList wrapped;
    for ( const QString &raw : rawLines )
    {
        if ( raw.isEmpty() )
        {
            wrapped << QString();
            continue;
        }
        int pos = 0;
        while ( pos < raw.size() )
        {
            const int remaining = raw.size() - pos;
            if ( remaining <= maxChars )
            {
                wrapped << raw.mid( pos );
                break;
            }
            int breakAt = raw.lastIndexOf( QLatin1Char( ' ' ), pos + maxChars );
            if ( breakAt <= pos )
            {
                wrapped << raw.mid( pos, maxChars );
                pos += maxChars;
            }
            else
            {
                wrapped << raw.mid( pos, breakAt - pos );
                pos = breakAt + 1;
            }
        }
    }
    return wrapped;
}

QByteArray escapePdfLiteral( const QString &line )
{
    QString escaped;
    escaped.reserve( line.size() + 8 );
    for ( const QChar &ch : line )
    {
        if ( ch == QLatin1Char( '\\' ) || ch == QLatin1Char( '(' ) || ch == QLatin1Char( ')' ) )
        {
            escaped.append( QLatin1Char( '\\' ) );
            escaped.append( ch );
        }
        else if ( ch.unicode() >= 0x20 && ch.unicode() <= 0x7E )
        {
            escaped.append( ch );
        }
        else
        {
            escaped.append( QLatin1Char( '?' ) );
        }
    }
    return escaped.toLatin1();
}

bool writeStudyReportPdf( const StudyReport &report, const QString &outputPath,
                          QString *errorMessage )
{
    // Minimal single-font multi-page PDF 1.4 generator (Helvetica, US Letter 612x792).
    // Wraps long lines to 80 characters and paginates at 48 lines per page so
    // trend observations and run summaries never clip off the page edges.
    constexpr int kMaxCharsPerLine = 80;
    constexpr int kLinesPerPage = 48;
    constexpr int kFontSizePt = 10;
    constexpr int kLeadingPt = 14;
    constexpr int kLeftMarginPt = 50;
    constexpr int kTopStartY = 742;

    const QStringList lines = wrapTextLines( collectTextLines( report ), kMaxCharsPerLine );
    QVector<QByteArray> pageStreams;
    const int totalLines = lines.size();
    const int pageCount = qMax( 1, ( totalLines + kLinesPerPage - 1 ) / kLinesPerPage );
    pageStreams.reserve( pageCount );

    for ( int pageIdx = 0; pageIdx < pageCount; ++pageIdx )
    {
        QByteArray stream;
        stream.append( "BT\n" );
        stream.append( QStringLiteral( "/F1 %1 Tf\n%2 %3 Td\n" )
                           .arg( kFontSizePt )
                           .arg( kLeftMarginPt )
                           .arg( kTopStartY )
                           .toLatin1() );
        const int startLine = pageIdx * kLinesPerPage;
        const int endLine = qMin( totalLines, startLine + kLinesPerPage );
        for ( int i = startLine; i < endLine; ++i )
        {
            if ( i > startLine )
                stream.append( QStringLiteral( "0 -%1 Td\n" ).arg( kLeadingPt ).toLatin1() );
            stream.append( '(' );
            stream.append( escapePdfLiteral( lines.at( i ) ) );
            stream.append( ") Tj\n" );
        }
        stream.append( "ET\n" );
        pageStreams.append( stream );
    }

    QByteArray pdf;
    pdf.append( "%PDF-1.4\n" );

    QVector<qint64> offsets;
    auto addObject = [&]( int num, const QByteArray &data ) {
        offsets.resize( qMax( offsets.size(), num + 1 ) );
        offsets[num] = pdf.size();
        pdf.append( QStringLiteral( "%1 0 obj\n" ).arg( num ).toUtf8() );
        pdf.append( data );
        pdf.append( "\nendobj\n" );
    };

    // 1: Catalog, 2: Pages, 3: Font, then (4 + 2*p) = Page p, (5 + 2*p) = Contents p.
    QStringList kidRefs;
    kidRefs.reserve( pageCount );
    for ( int p = 0; p < pageCount; ++p )
        kidRefs << QStringLiteral( "%1 0 R" ).arg( 4 + 2 * p );

    addObject( 1, "<< /Type /Catalog /Pages 2 0 R >>" );
    addObject( 2, QStringLiteral( "<< /Type /Pages /Kids [%1] /Count %2 >>" )
                      .arg( kidRefs.join( QLatin1Char( ' ' ) ) )
                      .arg( pageCount )
                      .toLatin1() );
    addObject( 3, "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>" );

    for ( int p = 0; p < pageCount; ++p )
    {
        const int pageObj = 4 + 2 * p;
        const int contentObj = 5 + 2 * p;
        addObject( pageObj,
                   QStringLiteral( "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
                                   "/Resources << /Font << /F1 3 0 R >> >> /Contents %1 0 R >>" )
                       .arg( contentObj )
                       .toLatin1() );
        const QByteArray &stream = pageStreams.at( p );
        addObject( contentObj,
                   QStringLiteral( "<< /Length %1 >>\nstream\n" ).arg( stream.size() ).toLatin1()
                       + stream + "\nendstream" );
    }

    // xref
    const qint64 xrefPos = pdf.size();
    pdf.append( "xref\n" );
    pdf.append( QStringLiteral( "0 %1\n" ).arg( offsets.size() ).toUtf8() );
    pdf.append( "0000000000 65535 f \n" );
    for ( int i = 1; i < offsets.size(); ++i )
    {
        pdf.append( QStringLiteral( "%1 00000 n \n" )
                        .arg( offsets[i], 10, 10, QLatin1Char( '0' ) )
                        .toUtf8() );
    }

    // trailer
    pdf.append( "trailer\n" );
    pdf.append( QStringLiteral( "<< /Size %1 /Root 1 0 R >>\n" ).arg( offsets.size() ).toUtf8() );
    pdf.append( "startxref\n" );
    pdf.append( QByteArray::number( xrefPos ) );
    pdf.append( "\n%%EOF\n" );

    return writeAtomicBytes( outputPath, pdf, errorMessage );
}

QString exportStudyReport( const StudyReport &report, const QString &outputPath,
                           const QString &format )
{
    QString fmt = format.toLower();
    if ( fmt == QLatin1String( "md" ) )
        fmt = QStringLiteral( "markdown" );
    else if ( fmt == QLatin1String( "tex" ) )
        fmt = QStringLiteral( "latex" );

    if ( fmt == QLatin1String( "markdown" ) )
    {
        QString err;
        if ( !writeAtomicBytes( outputPath, renderStudyReportMarkdown( report ).toUtf8(), &err ) )
            return err;
        return QString();
    }
    else if ( fmt == QLatin1String( "latex" ) )
    {
        QString err;
        if ( !writeAtomicBytes( outputPath, renderStudyReportLatex( report ).toUtf8(), &err ) )
            return err;
        return QString();
    }
    else if ( fmt == QLatin1String( "pdf" ) )
    {
        QString err;
        if ( !writeStudyReportPdf( report, outputPath, &err ) )
            return err;
        return QString();
    }

    return QStringLiteral( "Unsupported format: %1 (expected markdown, latex, or pdf)" ).arg( format );
}

} // namespace sicnu::study
