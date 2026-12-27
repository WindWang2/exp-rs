/***************************************************************************
 * test_i18n_migrated_translations.cpp — Track 17 R4 (WP-F guard)
 *
 * Guards the zh_CN backfill entries created by the WP-B migrations and
 * representative namespace-context regressions.
 *
 * WHY THIS EXISTS: Qt 6 moc exposes namespace-qualified class names for
 * namespaced classes and short class names for global classes. The tracked
 * .ts/.qm catalog must key each migrated string under that exact runtime
 * context; a context drift makes Chinese-locale users see English source
 * text even though the completeness gate still counts a finished entry.
 *
 * This gate loads the compiled sicnu_zh_CN.qm and pins a representative
 * sample of migrated (context, source, translation) triples through the
 * same QCoreApplication::translate lookup path used at runtime.
 ***************************************************************************/
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QFile>
#include <QString>
#include <QTranslator>

#include <cstring>
#include <vector>

#ifndef CMAKE_SOURCE_DIR
#define CMAKE_SOURCE_DIR "."
#endif

namespace {

QString loadTs()
{
  QFile f( QStringLiteral( CMAKE_SOURCE_DIR "/resources/translations/sicnu_zh_CN.ts" ) );
  REQUIRE( f.open( QIODevice::ReadOnly | QIODevice::Text ) );
  return QString::fromUtf8( f.readAll() );
}

/// True when <context><name>ctx</name> ... <source>src</source> carries a
/// non-empty <translation>. Text-level matching (same technique as
/// test_i18n's NOOP gates); sources here contain no XML-special chars
/// except '<'/'&' which are escaped exactly as lupdate stores them.
bool hasTranslation( const QString &ts, const QString &ctx, const QString &src )
{
  const QString ctxBlock = QStringLiteral(
      "<context>\n    <name>%1</name>" ).arg( ctx );
  const int ctxStart = ts.indexOf( ctxBlock );
  if ( ctxStart < 0 )
    return false;
  const int ctxEnd = ts.indexOf( QStringLiteral( "</context>" ), ctxStart );
  if ( ctxEnd < 0 )
    return false;
  const QString body = ts.mid( ctxStart, ctxEnd - ctxStart );
  const QString needle = QStringLiteral( "<source>%1</source>" ).arg( src );
  const int srcPos = body.indexOf( needle );
  if ( srcPos < 0 )
    return false;
  const int trPos = body.indexOf( QStringLiteral( "<translation>" ), srcPos );
  const int msgEnd = body.indexOf( QStringLiteral( "</message>" ), srcPos );
  if ( trPos < 0 || msgEnd < 0 || trPos > msgEnd )
    return false;
  const int trStop = body.indexOf( QStringLiteral( "</translation>" ), trPos );
  // No close tag (or one that belongs to a later message): mid() treats a
  // negative length as "through the end", so the next message's translation
  // makes this empty entry look translated.
  if ( trStop < 0 || trStop > msgEnd )
    return false;
  const int openLen = static_cast<int>( strlen( "<translation>" ) );
  const int textLen = trStop - trPos - openLen;
  if ( textLen < 0 )
    return false;
  return body.mid( trPos + openLen, textLen ).trimmed().isEmpty() == false;
}

QCoreApplication *ensureCoreApp()
{
  if ( QCoreApplication::instance() )
    return QCoreApplication::instance();
  static int argc = 1;
  static char appName[] = "test_i18n_migrated_translations";
  static char *argv[] = { appName, nullptr };
  static QCoreApplication *app = new QCoreApplication( argc, argv );
  return app;
}

} // namespace

TEST_CASE( "WP-B migrated strings resolve in the compiled zh_CN catalog", "[i18n][migrated]" )
{
  const QString ts = loadTs();
  ensureCoreApp();
  const QString qmPath = QCoreApplication::applicationDirPath()
                         + QStringLiteral( "/resources/translations/sicnu_zh_CN.qm" );
  INFO( "qm path: " << qmPath.toStdString() );
  REQUIRE( QFile::exists( qmPath ) );

  QTranslator translator;
  REQUIRE( translator.load( qmPath ) );
  REQUIRE( QCoreApplication::installTranslator( &translator ) );

  struct Triple
  {
    const char *ctx;
    const char *src;
    const char *zh;
  };
  // One representative per migrated/regressed context. Contexts are the RUNTIME ones:
  // Qt 6 moc emits the namespace-qualified name in staticMetaObject (see the
  // generated moc_cartography_dock.cpp string table), while global classes keep
  // their short names. VaWorkbenchPanel's per-band string is authored via a
  // QObject-context tr().
  const std::vector<Triple> triples = {
    { "sicnu::app::CartographyDock", "Cartography Workbench", "制图工作台" },
    { "sicnu::agent::AgentCopilotDockWidget", "AI Copilot Assistant", "AI 副驾驶助手" },
    { "sicnu::app::teaching::LabCockpitDock", "Capsule exported: %1 (%2 bytes)", "胶囊已导出：%1（%2 字节）" },
    { "QObject", "Per-band means (sampled estimate %1×%2)", "各波段均值（采样估计 %1×%2）" },
    { "sicnu::app::va::VaCursorProbe", "Cursor coordinates could not be transformed to the layer CRS.", "光标坐标无法变换到图层坐标系 (CRS)。" },
    { "sicnu::agent::LlmSettingsDialog", "Connection failed: %1", "连接失败：%1" },
    { "GuidedWorkflowWidget", "Run this step", "执行此步" },
    { "sicnu::app::StepExplanationPanel", "Cannot explain this step", "无法解释此步骤" },
    { "sicnu::app::RsOperatorCatalogPanel", "Remote Sensing Operator Catalog", "遥感算子目录" },
    { "QgisDesktopWindow", "Undergraduate Lab Teaching Workbench", "遥感实验学习工作台" },
    { "QObject", "Undergraduate Lab Teaching Workbench", "遥感实验学习工作台" },
    { "sicnu::app::RunHistoryDialog", "All projects", "全部项目" },
    { "sicnu::app::RunHistoryModel", "Algorithm", "算法" },
    { "sicnu::app::RunHistoryAggregateModel", "Project", "项目" },
    // Nested class without Q_OBJECT: tr() inside
    // QgsFieldMappingModel::ExpressionContextGenerator resolves to the outer
    // class static tr, so the runtime context stays "QgsFieldMappingModel".
    { "QgsFieldMappingModel", "Field Mapping", "字段映射" },
  };

  for ( const Triple &t : triples )
  {
    CAPTURE( t.ctx );
    CAPTURE( t.src );
    CHECK( hasTranslation( ts, QString::fromUtf8( t.ctx ), QString::fromUtf8( t.src ) ) );
    CHECK( QCoreApplication::translate( t.ctx, t.src ) == QString::fromUtf8( t.zh ) );
  }
}
