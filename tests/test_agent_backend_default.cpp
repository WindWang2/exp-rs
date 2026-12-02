// tests/test_agent_backend_default.cpp
// pi-p4-p5-acceptance-default: the agent conversation backend default must
// match the documented acceptance state, and the other backend must stay
// reachable. Plan section 10 (docs/superpowers/plans/
// 2026-11-15-vendored-pi-product-agent.md): Pi becomes the default only after
// the P5 visible delivery passes; Native remains selectable for one migration
// cycle, and the switch happens on new sessions, never mid-run.
#include <catch2/catch_test_macros.hpp>

#include "agent/agent_copilot_dock_widget.h"
#include "agent/runtime/native_conversation_runtime.h"
#include "agent/runtime/pi_conversation_runtime.h"
#include "processing/framework/task_center.h"
#include "support/qsettings_redirect.h"
#include "support/qt_lifecycle.h"

#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>

#include <memory>

#include <qgsapplication.h>

CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

using sicnu::agent::AgentCopilotDockWidget;
using sicnu::agent::runtime::NativeConversationRuntime;
using sicnu::agent::runtime::PiConversationRuntime;

namespace
{
// The documented default, kept in lockstep with the QSettings fallback in
// src/agent/agent_copilot_dock_widget.cpp (backend combo construction). If the
// acceptance matrix passes in full, that literal and this constant flip to
// "pi" in the same commit (.planning/pi-p4-p5-acceptance-default/DECISIONS.md
// D10/D12).
constexpr auto kDocumentedDefaultBackend = "native";

exprs_test::QSettingsUserRootRedirect s_settingsRedirect;

void ensureQtApp()
{
  qputenv( "SICNU_LLM_KEYCHAIN", "0" );
  QSettings::setDefaultFormat( QSettings::IniFormat );
  QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
  QCoreApplication::setApplicationName(
    QStringLiteral( "agent-backend-default-%1" ).arg( QCoreApplication::applicationPid() ) );
  if ( !QCoreApplication::instance() )
  {
    static int argc = 1;
    static char appName[] = "test_agent_backend_default";
    static char *argv[] = { appName, nullptr };
    new QApplication( argc, argv );
  }
}

// A receipt-only prefix for realism: dock construction wires the runtime
// without verifying the receipt or spawning a process, but a laid-out prefix
// mirrors how production docks are constructed with the Pi backend selected.
QTemporaryDir *makeReceiptOnlyPrefix()
{
  auto *prefix = new QTemporaryDir();
  QFile receipt( prefix->filePath( QStringLiteral( "share/sicnu-geo-rs/pi-runtime.json" ) ) );
  if ( receipt.open( QIODevice::WriteOnly ) )
    receipt.write( "{\"fixture\":\"receipt-only-backend-default\"}" );
  return prefix;
}

} // namespace

TEST_CASE( "Fresh settings select the documented default conversation backend",
           "[agent][dock][backend-default]" )
{
  ensureQtApp();
  QSettings().remove( QStringLiteral( "agent/conversationBackend" ) );
  auto &center = sicnu::TaskCenter::instance();
  AgentCopilotDockWidget dock( nullptr, center, QString(), QString() );
  auto *combo = dock.findChild<QComboBox *>( QStringLiteral( "agentConversationBackend" ) );
  REQUIRE( combo != nullptr );
  CHECK( combo->currentData().toString() == QLatin1String( kDocumentedDefaultBackend ) );
  if ( QLatin1String( kDocumentedDefaultBackend ) == QLatin1String( "native" ) )
  {
    CHECK( dock.findChild<NativeConversationRuntime *>() != nullptr );
    CHECK( dock.findChild<PiConversationRuntime *>() == nullptr );
  }
  else
  {
    CHECK( dock.findChild<PiConversationRuntime *>() != nullptr );
    CHECK( dock.findChild<NativeConversationRuntime *>() == nullptr );
  }
}

TEST_CASE( "Explicit native and pi selections stay reachable in both directions",
           "[agent][dock][backend-default]" )
{
  ensureQtApp();
  auto &center = sicnu::TaskCenter::instance();
  QTemporaryDir *prefix = makeReceiptOnlyPrefix();
  std::unique_ptr<QTemporaryDir> prefixOwner( prefix );
  REQUIRE( prefix->isValid() );

  QSettings().setValue( QStringLiteral( "agent/conversationBackend" ), QStringLiteral( "pi" ) );
  {
    AgentCopilotDockWidget piDock( nullptr, center, prefix->path(), QString() );
    auto *combo = piDock.findChild<QComboBox *>( QStringLiteral( "agentConversationBackend" ) );
    REQUIRE( combo != nullptr );
    CHECK( combo->currentData().toString() == QLatin1String( "pi" ) );
    CHECK( piDock.findChild<PiConversationRuntime *>() != nullptr );
    CHECK( piDock.findChild<NativeConversationRuntime *>() == nullptr );
  }

  QSettings().setValue( QStringLiteral( "agent/conversationBackend" ), QStringLiteral( "native" ) );
  {
    AgentCopilotDockWidget nativeDock( nullptr, center, prefix->path(), QString() );
    auto *combo = nativeDock.findChild<QComboBox *>( QStringLiteral( "agentConversationBackend" ) );
    REQUIRE( combo != nullptr );
    CHECK( combo->currentData().toString() == QLatin1String( "native" ) );
    CHECK( nativeDock.findChild<NativeConversationRuntime *>() != nullptr );
    CHECK( nativeDock.findChild<PiConversationRuntime *>() == nullptr );
  }

  // The recorded setting wins over the compile-time default in both
  // directions; a Pi-default migration cycle keeps Native one setting away.
  QSettings().setValue( QStringLiteral( "agent/conversationBackend" ),
                        QLatin1String( kDocumentedDefaultBackend ) );
  {
    AgentCopilotDockWidget defaultDock( nullptr, center, prefix->path(), QString() );
    auto *combo = defaultDock.findChild<QComboBox *>( QStringLiteral( "agentConversationBackend" ) );
    REQUIRE( combo != nullptr );
    CHECK( combo->currentData().toString() == QLatin1String( kDocumentedDefaultBackend ) );
  }
}
