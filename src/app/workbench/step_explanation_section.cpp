/***************************************************************************
 * step_explanation_section.cpp — see step_explanation_section.h
 ***************************************************************************/
#include "step_explanation_section.h"

#include "explain/adapters/provenance_file_evidence.h"
#include "explain/adapters/workflow_projection.h"
#include "workflow/workflow_ir_v2.h"

#include <QFileInfo>

#include <QVBoxLayout>

namespace sicnu::app
{

namespace
{

/// Re-render the step that is already on screen. Evidence swaps are not
/// visible until showStep runs; a closed section has nothing to repaint.
void refreshOpenStep( StepExplanationPanel *panel, const QString &runId,
                      const QStringList &problemCodes )
{
    if ( !panel || !panel->hasExplanation() )
        return;
    sicnu::explain::ExplanationRequest scoped = panel->lastRequest();
    scoped.runId = runId.toStdString();
    panel->showStep( scoped, problemCodes );
}

} // namespace

StepExplanationSection::StepExplanationSection( StepExplanationPanel::KnowledgeProvider knowledge,
                                                StepExplanationPanel::GuidanceProvider guidance,
                                                DocumentProvider document, QWidget *parent )
    : InspectorSection( parent ), m_document( std::move( document ) )
{
    // Evidence lives here (one adapter per run); the panel re-resolves it on
    // every render. attach/clear repaint a step that is already open.
    m_panel = new StepExplanationPanel( std::move( knowledge ), std::move( guidance ),
                                        [this]() -> const sicnu::explain::IExecutionEvidence *
                                        { return m_evidence.get(); },
                                        this );
    auto *layout = new QVBoxLayout( this );
    layout->setContentsMargins( 0, 0, 0, 0 );
    layout->addWidget( m_panel );
}

bool StepExplanationSection::supports( const SelectionContextSnapshot &snapshot ) const
{
    if ( !snapshot.hasPipelineNodeSelection() )
        return false;
    // Same rule as ProvenanceSection: the decision needs the provider
    // RESULT — a null document (dock not created yet) is unsupported, not a
    // note.
    if ( !m_document )
        return false;
    return m_document().has_value();
}

void StepExplanationSection::populate( const SelectionContextSnapshot &snapshot )
{
    std::optional<sicnu::workflow::WorkflowDocument> document =
        m_document ? m_document() : std::nullopt;
    if ( !document.has_value() )
    {
        m_panel->showNote( tr( "Pipeline documentation unavailable; cannot explain this node." ) );
        return;
    }

    std::vector<sicnu::explain::adapters::ProjectionProblem> projectionProblems;
    const std::optional<sicnu::explain::ExplanationRequest> request =
        sicnu::explain::adapters::projectWorkflowDocument( *document,
                                                           snapshot.selectedPipelineNodeId.toStdString(),
                                                           projectionProblems );
    if ( !request.has_value() )
    {
        m_panel->showNote( tr( "Node %1 is not in the current document; cannot explain." )
                               .arg( snapshot.selectedPipelineNodeId ) );
        return;
    }

    // Run scope: the current run ref (empty until a run finalizes — the
    // request stays plan-only-honest until then).
    sicnu::explain::ExplanationRequest scoped = *request;
    scoped.runId = m_runId.toStdString();
    m_panel->showStep( scoped, m_evidenceProblemCodes );
}

void StepExplanationSection::attachRunProvenance( const QString &provenanceFilePath )
{
    m_evidence.reset();
    m_runId.clear();
    m_evidenceProblemCodes.clear();
    if ( !provenanceFilePath.isEmpty() )
    {
        // The adapter owns the record-name grammar (single truth) and the strict
        // parse; loading ONE named record keeps the run-finish path off any
        // directory scan.
        std::vector<sicnu::explain::adapters::EvidenceLoadProblem> problems;
        m_evidence = sicnu::explain::adapters::ProvenanceFileEvidence::loadFromFile(
            provenanceFilePath.toStdString(), problems );
        for ( const auto &problem : problems )
            m_evidenceProblemCodes.append(
                QStringLiteral( "%1 [%2]: %3" )
                    .arg( QString::fromStdString( problem.code ),
                          QString::fromStdString( problem.file ),
                          QString::fromStdString( problem.message ) ) );
        if ( problems.empty() )
        {
            // The adapter is non-null; when the record loaded, the run id comes
            // from the same grammar the loader validated. A refused record
            // serves no run scope at all — the problem codes are the visible
            // result, not a leftover success.
            m_runId = QString::fromStdString(
                *sicnu::explain::adapters::ProvenanceFileEvidence::runIdFromFileName(
                    QFileInfo( provenanceFilePath ).fileName().toStdString() ) );
        }
    }
    refreshOpenStep( m_panel, m_runId, m_evidenceProblemCodes );
}

void StepExplanationSection::clearRunEvidence()
{
    m_evidence.reset();
    m_runId.clear();
    m_evidenceProblemCodes.clear();
    refreshOpenStep( m_panel, m_runId, m_evidenceProblemCodes );
}

bool StepExplanationSection::noteWorkflowIdentity( const QString &workflowId,
                                                   const QString &fingerprint )
{
    const QString key = workflowId + QLatin1Char( '/' ) + fingerprint;
    if ( m_identityKey == key )
        return false; // re-announce: live run evidence stays
    m_identityKey = key;
    clearRunEvidence();
    return true;
}

QStringList StepExplanationSection::evidenceProblemCodes() const
{
    return m_evidenceProblemCodes;
}

} // namespace sicnu::app
