// study_report_export.h — One-click academic report generation.
//
// Renders a sicnu.studyreport.v1 StudyReport into publication-ready
// Markdown, LaTeX, and PDF formats, strictly preserving the study
// analysis vocabulary: fact-only observations, parameter→result→trend
// triples, and explicit run status accounting.
#pragma once

#include "study/study_export.h"

#include <QString>
#include <QStringList>

namespace sicnu::study
{

/// Generates a structured Markdown report with YAML front matter.
QString renderStudyReportMarkdown( const StudyReport &report );

/// Generates a standalone publication-ready LaTeX document.
QString renderStudyReportLatex( const StudyReport &report );

/// Generates a minimal, deterministic single-or-multi-page PDF from the
/// markdown sections using raw PDF operators (no external dependencies).
bool writeStudyReportPdf( const StudyReport &report, const QString &outputPath,
                          QString *errorMessage = nullptr );

/// Atomically writes the report to disk. `format` must be "markdown", "latex",
/// or "pdf". Returns error message on failure, empty string on success.
QString exportStudyReport( const StudyReport &report, const QString &outputPath,
                           const QString &format );

} // namespace sicnu::study
