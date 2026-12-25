// tests/test_study_report_export.cpp — academic report exporter tests.
#include <catch2/catch_test_macros.hpp>

#include "study/study_report_export.h"

#include <QFile>
#include <QTemporaryDir>
#include <QJsonObject>

using namespace sicnu::study;

namespace
{

StudyReport makeReport()
{
    StudyReport report;
    report.studyId = QStringLiteral( "study-1" );
    report.experimentId = QStringLiteral( "exp-ndvi" );
    report.algorithmId = QStringLiteral( "rs:ndvi" );
    report.strategy = QStringLiteral( "grid" );
    report.generatedAtUtc = QDateTime::fromString( QStringLiteral( "2026-12-11T08:00:00Z" ), Qt::ISODate );
    report.recordedCount = 2;
    report.failedCount = 1;

    StudyRunRow row;
    row.pointId = QStringLiteral( "p0" );
    row.replicateIndex = 0;
    row.runId = QStringLiteral( "run-a" );
    row.status = QStringLiteral( "recorded" );
    row.seed = 42;
    row.metrics.insert( QStringLiteral( "ndvi_mean" ), 0.73 );
    QJsonObject statObj;
    statObj.insert( QStringLiteral( "mean" ), 0.85 );
    statObj.insert( QStringLiteral( "population_std_dev" ), 0.02 );
    statObj.insert( QStringLiteral( "min" ), 0.83 );
    statObj.insert( QStringLiteral( "max" ), 0.87 );
    statObj.insert( QStringLiteral( "run_count" ), 3.0 );
    row.metrics.insert( QStringLiteral( "oa_score" ), statObj );
    report.runTable.append( row );

    TrendTriple trend;
    trend.parameterPath = QStringLiteral( "threshold" );
    trend.metricName = QStringLiteral( "ndvi_mean" );
    trend.trend = QStringLiteral( "increasing" );
    trend.observation = QStringLiteral( "ndvi_mean rose from 0.10 to 0.73" );
    report.narrative.append( trend );

    report.paretoPointIds.append( QStringLiteral( "p0" ) );
    return report;
}

} // namespace

TEST_CASE( "renderStudyReportMarkdown carries yaml front matter and trend narrative",
           "[study][report]" )
{
    const QString md = renderStudyReportMarkdown( makeReport() );
    REQUIRE( md.contains( QStringLiteral( "document_type: \"sicnu.studyreport.v1\"" ) ) );
    REQUIRE( md.contains( QStringLiteral( "| Recorded | 2 |" ) ) );
    REQUIRE( md.contains( QStringLiteral( "| Failed | 1 |" ) ) );
    REQUIRE( md.contains( QStringLiteral( "`p0`" ) ) );
    REQUIRE( md.contains( QStringLiteral( "oa_score=0.85 (+/-0.02)" ) ) );
    REQUIRE( md.contains( QStringLiteral( "ndvi_mean rose from 0.10 to 0.73" ) ) );
}

TEST_CASE( "renderStudyReportLatex escapes specials and emits standalone document",
           "[study][report]" )
{
    const QString tex = renderStudyReportLatex( makeReport() );
    REQUIRE( tex.contains( QStringLiteral( "\\documentclass" ) ) );
    REQUIRE( tex.contains( QStringLiteral( "\\begin{document}" ) ) );
    REQUIRE( tex.contains( QStringLiteral( "\\end{document}" ) ) );
    REQUIRE( tex.contains( QStringLiteral( "rs:ndvi" ) ) ); // fixture algorithm id has no underscore
    REQUIRE( tex.contains( QStringLiteral( "ndvi_mean" ) ) == false ); // underscore escaped
    REQUIRE( tex.contains( QStringLiteral( "\\_" ) ) );
    REQUIRE( tex.contains( QStringLiteral( "Recorded & 2" ) ) );
    REQUIRE( tex.contains( QStringLiteral( "oa\\_score=0.85 ($\\pm$0.02)" ) ) );
    REQUIRE( tex.contains( QStringLiteral( "\\begin{longtable}{lllll}" ) ) == false );
    REQUIRE( tex.contains( QStringLiteral( "p{0.36\\textwidth}" ) ) );
}

TEST_CASE( "exportStudyReport writes valid pdf bytes with xref trailer",
           "[study][report]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString path = tmp.filePath( QStringLiteral( "report.pdf" ) );
    const QString err = exportStudyReport( makeReport(), path, QStringLiteral( "pdf" ) );
    REQUIRE( err.isEmpty() );

    QFile f( path );
    REQUIRE( f.open( QIODevice::ReadOnly ) );
    const QByteArray bytes = f.readAll();
    REQUIRE( bytes.startsWith( "%PDF-1.4" ) );
    REQUIRE( bytes.contains( "startxref" ) );
    REQUIRE( bytes.trimmed().endsWith( "%%EOF" ) );
    REQUIRE( bytes.contains( "/Type /Catalog" ) );
}

TEST_CASE( "exportStudyReport paginates and wraps long PDF trend narratives",
           "[study][report]" )
{
    StudyReport report = makeReport();
    for ( int i = 0; i < 40; ++i )
    {
        TrendTriple t;
        t.parameterPath = QStringLiteral( "param_%1" ).arg( i );
        t.metricName = QStringLiteral( "metric_%1" ).arg( i );
        t.trend = QStringLiteral( "monotonic_increasing" );
        t.observation = QStringLiteral(
            "Long observation text #%1 describing monotonic sensitivity across all parameter steps "
            "without clipping past the right margin or overflowing the bottom of page one." ).arg( i );
        report.narrative.append( t );
    }
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString path = tmp.filePath( QStringLiteral( "multipage.pdf" ) );
    const QString err = exportStudyReport( report, path, QStringLiteral( "pdf" ) );
    REQUIRE( err.isEmpty() );

    QFile f( path );
    REQUIRE( f.open( QIODevice::ReadOnly ) );
    const QByteArray bytes = f.readAll();
    REQUIRE( bytes.startsWith( "%PDF-1.4" ) );
    REQUIRE( bytes.contains( "/Count 1 >>" ) == false );
    // Word wrap may split "Long" from the rest of the observation, but the
    // last narrative must still be present rather than clipped off the PDF.
    REQUIRE( bytes.contains( "observation text #39" ) );
    REQUIRE( bytes.trimmed().endsWith( "%%EOF" ) );
}

TEST_CASE( "exportStudyReport rejects unsupported formats honestly",
           "[study][report]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString err = exportStudyReport( makeReport(), tmp.filePath( QStringLiteral( "x.docx" ) ),
                                           QStringLiteral( "docx" ) );
    REQUIRE( err.contains( QStringLiteral( "Unsupported format" ) ) );
}

TEST_CASE( "renderStudyReportLatex escapes backslashes without re-escaping braces",
           "[study][report]" )
{
    StudyReport report = makeReport();
    report.experimentId = QStringLiteral( "a\\b{c}" );
    const QString tex = renderStudyReportLatex( report );
    REQUIRE( tex.contains( QStringLiteral( "a\\textbackslash{}b\\{c\\}" ) ) );
    REQUIRE( tex.contains( QStringLiteral( "\\textbackslash\\{" ) ) == false );
    REQUIRE( tex.contains( QStringLiteral( "\\section{Pareto Front}" ) ) );
}

TEST_CASE( "PDF academic report includes execution runs and the Pareto front",
           "[study][report]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString path = tmp.filePath( QStringLiteral( "sections.pdf" ) );
    const QString err = exportStudyReport( makeReport(), path, QStringLiteral( "pdf" ) );
    REQUIRE( err.isEmpty() );

    QFile f( path );
    REQUIRE( f.open( QIODevice::ReadOnly ) );
    const QByteArray bytes = f.readAll();
    REQUIRE( bytes.contains( "2. Execution Runs" ) );
    REQUIRE( bytes.contains( "ndvi_mean=0.73" ) );
    REQUIRE( bytes.contains( "oa_score=0.85" ) );
    REQUIRE( bytes.contains( "4. Pareto Front" ) );
}
