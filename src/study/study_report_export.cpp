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
    QString out = input;
    out.replace( QLatin1Char( '\\' ), QStringLiteral( "\\textbackslash{}" ) );
    out.replace( QLatin1Char( '&' ), QStringLiteral( "\\&" ) );
    out.replace( QLatin1Char( '%' ), QStringLiteral( "\\%" ) );
    out.replace( QLatin1Char( '$' ), QStringLiteral( "\\$" ) );
    out.replace( QLatin1Char( '#' ), QStringLiteral( "\\#" ) );
    out.replace( QLatin1Char( '_' ), QStringLiteral( "\\_" ) );
    out.replace( QLatin1Char( '{' ), QStringLiteral( "\\{" ) );
    out.replace( QLatin1Char( '}' ), QStringLiteral( "\\}" ) );
    out.replace( QLatin1Char( '~' ), QStringLiteral( "\\textasciitilde{}" ) );
    out.replace( QLatin1Char( '^' ), QStringLiteral( "\\textasciicircum{}" ) );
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
    lines << QStringLiteral( "2. Trend Analysis" );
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
    ts << "\\begin{longtable}{lllll}\n";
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

    ts << "\\end{document}\n";
    return out;
}

bool writeStudyReportPdf( const StudyReport &report, const QString &outputPath,
                          QString *errorMessage )
{
    // Minimal single-font PDF generator for the academic report.
    // Uses standard PDF 1.4 syntax with Helvetica.
    QString contentStream;
    QTextStream ts( &contentStream );
    ts << "BT\n/F1 18 Tf\n50 780 Td\n";

    const QStringList lines = collectTextLines( report );
    bool first = true;
    for ( const QString &line : lines )
    {
        if ( !first )
            ts << "0 -20 Td\n";
        QString escaped = line;
        escaped.replace( QLatin1Char( '\\' ), QStringLiteral( "\\\\" ) );
        escaped.replace( QLatin1Char( '(' ), QStringLiteral( "\\(" ) );
        escaped.replace( QLatin1Char( ')' ), QStringLiteral( "\\)" ) );
        ts << "(" << escaped << ") Tj\n";
        first = false;
    }
    ts << "ET\n";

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

    // 1: Catalog
    addObject( 1, "<< /Type /Catalog /Pages 2 0 R >>" );
    // 2: Pages
    addObject( 2, "<< /Type /Pages /Kids [3 0 R] /Count 1 >>" );
    // 3: Page
    addObject( 3, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
                  "/Resources << /Font << /F1 4 0 R >> >> /Contents 5 0 R >>" );
    // 4: Font
    addObject( 4, "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>" );
    // 5: Contents
    QByteArray stream = contentStream.toUtf8();
    addObject( 5, QStringLiteral( "<< /Length %1 >>\nstream\n" ).arg( stream.size() ).toUtf8()
                      + stream + "\nendstream" );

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
