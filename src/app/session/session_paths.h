// session_paths.h — the one owner of the user-level session directory path
// (session-resilience track, GOAL 02). Qt Core inline: safe for the shell,
// main.cpp and the session dialogs; the Qt-free cores take the path as a
// parameter instead of including this.
#ifndef SICNU_APP_SESSION_SESSION_PATHS_H
#define SICNU_APP_SESSION_SESSION_PATHS_H

#include <QDir>
#include <QStandardPaths>
#include <QString>

namespace sicnu::app::session
{

/// AppDataLocation/session — crash markers, safe-mode requests, recent
/// projects. Same identity the QSettings INI store uses (organizationName
/// SICNU / applicationName SICNU GEO RS).
inline QString sessionDataDir()
{
  return QDir( QStandardPaths::writableLocation( QStandardPaths::AppDataLocation ) )
    .filePath( QStringLiteral( "session" ) );
}

} // namespace sicnu::app::session

#endif // SICNU_APP_SESSION_SESSION_PATHS_H
