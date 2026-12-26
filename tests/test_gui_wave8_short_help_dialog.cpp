// test_gui_wave8_short_help_dialog.cpp — wave8 regression for the
// QgsProcessingAlgorithmDialogBase::moveShortHelpToTab double free (#2875
// table 4 item 2, introduced by sweep 6f82436040): the collapse button is a
// child of the splitter handle, and deleting it AFTER mTabWidget->addTab()
// moved the help browser out of the splitter crashed in QObject::~QObject —
// QSplitter had already destroyed that handle together with the button.
// Opening an algorithm dialog whose short help is non-empty and closing it
// must not crash, and the help must land in its own Guide tab.
#include <catch2/catch_test_macros.hpp>

#include "app/dialogs/sicnu_algorithm_dialog.h"
#include "qgsapplication.h"
#include "qgsprocessingalgorithm.h"
#include "qgsprocessingregistry.h"

#include <QApplication>
#include <QCoreApplication>
#include <QScopeGuard>
#include <QTabWidget>

namespace
{

int fake_argc = 1;
char fake_argv0[] = "test_gui_wave8_short_help_dialog";
char *fake_argv[] = { fake_argv0, nullptr };

void ensureQgisApplication()
{
  if ( QApplication::instance() )
    return;
  static auto *application = new QgsApplication( fake_argc, fake_argv, true );
  ( void ) application;
  QgsApplication::initQgis();
}

/// Minimal algorithm whose non-empty short help drives the hasHelp branch of
/// moveShortHelpToTab — the exact path the double free lived on.
class ShortHelpWave8Algorithm : public QgsProcessingAlgorithm
{
  public:
    QString name() const override { return QStringLiteral( "wave8_short_help_algorithm" ); }
    QString displayName() const override { return QStringLiteral( "Wave8 Short Help Algorithm" ); }
    QString group() const override { return QStringLiteral( "Wave8" ); }
    QString groupId() const override { return QStringLiteral( "wave8" ); }
    ShortHelpWave8Algorithm *createInstance() const override { return new ShortHelpWave8Algorithm; }
    void initAlgorithm( const QVariantMap & ) override
    {
      addParameter( new QgsProcessingParameterString(
        QStringLiteral( "DETAIL" ), QStringLiteral( "Descriptive layer title" ) ) );
    }
    QString shortHelpString() const override
    {
      return QStringLiteral( "Help text that forces the Guide tab relocation." );
    }
    QVariantMap processAlgorithm( const QVariantMap &, QgsProcessingContext &,
                                  QgsProcessingFeedback * ) override
    {
      return {};
    }
};

class ShortHelpWave8Provider : public QgsProcessingProvider
{
  public:
    QString id() const override { return QStringLiteral( "wave8_provider" ); }
    QString name() const override { return QStringLiteral( "Wave8 Provider" ); }
    void loadAlgorithms() override { addAlgorithm( new ShortHelpWave8Algorithm ); }
};

} // namespace

TEST_CASE( "wave8: an algorithm dialog with short help opens and closes"
           " without a double free (#2875)",
           "[wave8][gui][short_help]" )
{
  ensureQgisApplication();

  auto *registry = QgsApplication::processingRegistry();
  auto *provider = new ShortHelpWave8Provider;
  REQUIRE( registry->addProvider( provider ) );
  const auto removeProvider = qScopeGuard( [registry, provider]
  {
    registry->removeProvider( provider );
  } );

  SicnuAlgorithmDialog dialog;
  // Same open path as the toolbox (main_window_processing): the registry's
  // initialized prototype, then create() for an owned, provider-backed
  // instance.
  const QgsProcessingAlgorithm *prototype = registry->algorithmById(
    QStringLiteral( "wave8_provider:wave8_short_help_algorithm" ) );
  REQUIRE( prototype );
  dialog.setAlgorithm( prototype->create() );

  // The crash was HERE: buildParameterWidgets() runs moveShortHelpToTab,
  // whose pre-fix tail deleted mButtonCollapse after addTab() had already
  // let QSplitter destroy the handle owning it.
  dialog.buildParameterWidgets();

  auto *tabs = dialog.findChild<QTabWidget *>( QStringLiteral( "mTabWidget" ) );
  REQUIRE( tabs );
  CHECK( tabs->count() == 3 ); // parameters, log, and the relocated Guide tab

  dialog.close();
  // Scope end destroys the dialog: nothing may crash after the relocation.
}
