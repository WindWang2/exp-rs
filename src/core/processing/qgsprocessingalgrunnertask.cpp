/***************************************************************************
                         qgsprocessingalgrunnertask.cpp
                         ------------------------------
    begin                : May 2017
    copyright            : (C) 2017 by Nyall Dawson
    email                : nyall dot dawson at gmail dot com
 ***************************************************************************/

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "qgsprocessingalgrunnertask.h"

#include <memory>

#include "qgsmessagelog.h"
#include "qgsprocessingalgorithm.h"
#include "qgsprocessingcontext.h"
#include "qgsprocessingfeedback.h"

#include "moc_qgsprocessingalgrunnertask.cpp"

QgsProcessingAlgRunnerTask::QgsProcessingAlgRunnerTask( const QgsProcessingAlgorithm *algorithm, const QVariantMap &parameters, QgsProcessingContext &context, QgsProcessingFeedback *feedback, Flags flags )
  : QgsTask( tr( "Executing “%1”" ).arg( algorithm->displayName() ), flags & ( !( algorithm->flags() & Qgis::ProcessingAlgorithmFlag::CanCancel ) ? ( ~QgsTask::CanCancel ) : ( ~QgsTask::Flags() ) ) )
  , mParameters( parameters )
  , mOwnedContext( std::make_unique<QgsProcessingContext>() )
  , mFeedback( feedback )
{
  mOwnedContext->copyThreadSafeSettings( context );
  if ( !mFeedback )
  {
    mOwnedFeedback = std::make_unique<QgsProcessingFeedback>();
    mFeedback = mOwnedFeedback.get();
  }
  try
  {
    mAlgorithm.reset( algorithm->create() );
    mAlgorithmPrepared = mAlgorithm && mAlgorithm->prepare( mParameters, *mOwnedContext, mFeedback );
    if ( !mAlgorithmPrepared )
      cancel();
  }
  catch ( QgsProcessingException &e )
  {
    QgsMessageLog::logMessage( e.what(), QObject::tr( "Processing" ), Qgis::MessageLevel::Critical );
    mFeedback->reportError( e.what() );
    cancel();
  }
}

void QgsProcessingAlgRunnerTask::cancel()
{
  if ( mFeedback )
    mFeedback->cancel();
  QgsTask::cancel();
}

bool QgsProcessingAlgRunnerTask::run()
{
  if ( isCanceled() )
    return false;

  connect( mFeedback, &QgsFeedback::progressChanged, this, &QgsProcessingAlgRunnerTask::setProgress );
  bool ok = false;
  try
  {
    mAlgorithmRun = true;
    mResults = mAlgorithm->runPrepared( mParameters, *mOwnedContext, mFeedback );
    ok = true;
  }
  catch ( QgsProcessingException &e )
  {
    QgsMessageLog::logMessage( e.what(), QObject::tr( "Processing" ), Qgis::MessageLevel::Critical );
    mFeedback->reportError( e.what() );
    return false;
  }
  return ok && !mFeedback->isCanceled();
}

void QgsProcessingAlgRunnerTask::finished( bool result )
{
  QVariantMap ppResults;
  if ( mAlgorithm && mAlgorithmRun )
    ppResults = mAlgorithm->postProcess( *mOwnedContext, mFeedback, result );
  emit executed( result, !ppResults.isEmpty() ? ppResults : mResults );
}
