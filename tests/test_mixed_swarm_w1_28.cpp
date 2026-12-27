/***************************************************************************
  tests/test_mixed_swarm_w1_28.cpp — Cluster W1-28 regression cases.

  Covers plugin-registration and preflight honesty:
    * an executor id belongs to its first plugin (no silent takeover);
    * a successful unload resets the barrier's drainer count, and a reload
      racing an active drain stays refused;
    * a binary-registered operator keeps its id and runs without an
      ensureLoaded hook;
    * unattached plugin menu actions are owned and deleted by the host;
    * a delegate answering with a non-object payload cannot kill the
      delivery thread;
    * a dangling extends chain / missing family default marks the entry's
      policies unconsultable without poisoning the whole projection.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>
#include "operators/framework/rs_operator.h"  // complete type: this TU creates/destroys RSOperator instances (arch-debt-layer2 fwd-decl in plugin_interface.h)

#include "plugins/framework/plugin_agent_tool_provider.h"
#include "plugins/framework/plugin_execution_barrier.h"
#include "plugins/framework/plugin_operator_adapter.h"
#include "plugins/framework/plugin_ui_host.h"
#include "plugins/framework/plugin_ui_schema_host.h"
#include "preflight/capability_mirror.h"

#include <operators/framework/rs_operator.h>

#include <QAction>
#include <QApplication>
#include <QPointer>
#include <QPushButton>
#include <QtTest/QTest>

#include <json/json.h>

#include <memory>
#include <string>

using namespace sicnu::plugins;

namespace
{

class TaggedTool : public exprs::IPluginAgentToolV1
{
  public:
    explicit TaggedTool( std::string tag )
        : mTag( std::move( tag ) )
    {
    }

    Json::Value execute( const Json::Value & ) override
    {
        Json::Value result( Json::objectValue );
        result["tag"] = mTag;
        return result;
    }

  private:
    std::string mTag;
};

class EchoOperator final : public sicnu::operators::RSOperator
{
  public:
    std::string name() const override { return "w128:echo"; }
    Json::Value run( const Json::Value &, sicnu::operators::RSOperatorContext & ) override
    {
        Json::Value result( Json::objectValue );
        result["echoed"] = true;
        return result;
    }
};

/// Minimal shell sink: owns what the renderer attaches.
class TestShellSink : public UiShellSink
{
  public:
    QWidget *settingsPage = nullptr;

    void attachDock( const QString &, const QString &, QWidget * ) override {}
    void attachMenuActions( const QString &, const QList<QAction *> & ) override {}
    void attachSettingsPage( const QString &, const QString &, QWidget *page ) override
    {
        settingsPage = page;
    }
    void releaseUi( const QString & ) override
    {
        delete settingsPage;
        settingsPage = nullptr;
    }
};

/// Delegate that answers with a bare string — valid JSON, wrong shape.
class StringDelegate : public UiInvokeDelegate
{
  public:
    int delivered = 0;

    Json::Value invoke( const Json::Value & ) override
    {
        ++delivered;
        return Json::Value( "not-an-object" );
    }
};

Json::Value buttonSchema()
{
    Json::Value schema( Json::objectValue );
    schema["version"] = 1;
    Json::Value page( Json::objectValue );
    page["id"] = "page.main";
    page["title"] = "Main";
    Json::Value button( Json::objectValue );
    button["id"] = "go";
    button["type"] = "button";
    button["label"] = "Go";
    Json::Value controls( Json::arrayValue );
    controls.append( button );
    page["controls"] = controls;
    Json::Value pages( Json::arrayValue );
    pages.append( page );
    schema["settingsPages"] = pages;
    return schema;
}

} // namespace

// ---------------------------------------------------------------------------
// Registration ownership
// ---------------------------------------------------------------------------

TEST_CASE( "an agent-tool executor id belongs to its first plugin",
           "[mixed][w1_28][plugins]" )
{
    using PluginAgentToolProvider = sicnu::plugins::PluginAgentToolProvider;
    PluginAgentToolProvider::unregisterPluginExecutors( "w128-owner-a" );
    PluginAgentToolProvider::unregisterPluginExecutors( "w128-owner-b" );

    CHECK( PluginAgentToolProvider::registerExecutor(
      "w128-owner-a", "w128-tool", std::make_shared<TaggedTool>( "first" ) ) );
    // A later plugin may not replace another plugin's execution code; the
    // owner record and the stored executor stay consistent.
    CHECK_FALSE( PluginAgentToolProvider::registerExecutor(
      "w128-owner-b", "w128-tool", std::make_shared<TaggedTool>( "second" ) ) );
    const Json::Value executed = PluginAgentToolProvider::execute( "w128-tool", Json::Value() );
    CHECK( executed["tag"].asString() == "first" );

    PluginAgentToolProvider::unregisterPluginExecutors( "w128-owner-a" );
    CHECK_FALSE( PluginAgentToolProvider::hasExecutor( "w128-tool" ) );
    // With the owner gone the id is free again.
    CHECK( PluginAgentToolProvider::registerExecutor(
      "w128-owner-b", "w128-tool", std::make_shared<TaggedTool>( "second" ) ) );
    CHECK( PluginAgentToolProvider::execute( "w128-tool", Json::Value() )["tag"].asString()
           == "second" );
    PluginAgentToolProvider::unregisterPluginExecutors( "w128-owner-b" );
}

// ---------------------------------------------------------------------------
// Execution barrier generation hygiene
// ---------------------------------------------------------------------------

TEST_CASE( "a successful unload resets the barrier drainer count",
           "[mixed][w1_28][plugins]" )
{
    const std::string id = "w128-barrier";
    auto &barrier = PluginExecutionBarrier::instance();

    // Successful unload: beginDrain -> close. The drainer must not survive
    // into the next generation.
    barrier.beginDrain( id );
    barrier.close( id );
    barrier.open( id );
    CHECK_FALSE( barrier.isRefusing( id ) );
    // A later unload timeout's cancel must actually clear draining.
    barrier.beginDrain( id );
    CHECK( barrier.isRefusing( id ) );
    barrier.cancelDrain( id );
    CHECK_FALSE( barrier.isRefusing( id ) );
    CHECK( barrier.acquire( id ) != nullptr );
}

TEST_CASE( "a reload racing an active drain stays refused",
           "[mixed][w1_28][plugins]" )
{
    const std::string id = "w128-barrier-race";
    auto &barrier = PluginExecutionBarrier::instance();

    barrier.beginDrain( id );
    barrier.open( id ); // must NOT clear a still-active drain
    CHECK( barrier.isRefusing( id ) );
    CHECK( barrier.acquire( id ) == nullptr );
    barrier.cancelDrain( id );
    CHECK_FALSE( barrier.isRefusing( id ) );
}

// ---------------------------------------------------------------------------
// Binary-registered operator adapter
// ---------------------------------------------------------------------------

TEST_CASE( "a binary-registered operator keeps its id and runs without ensureLoaded",
           "[mixed][w1_28][plugins]" )
{
    sicnu::processing::AlgorithmDescriptor descriptor;
    descriptor.id = "w128:binary-op";
    descriptor.displayName = "Binary Op";

    auto factory = []() -> std::unique_ptr<sicnu::operators::RSOperator> {
        return std::make_unique<EchoOperator>();
    };
    // No manifest and no ensureLoaded hook: the registration itself proves
    // the plugin loaded, so the missing hook must not read as unavailable.
    PluginOperatorAdapter adapter( descriptor, std::string(), factory, nullptr );
    CHECK( adapter.algorithmId() == "w128:binary-op" );

    const Json::Value result = adapter.execute( Json::Value( Json::objectValue ), nullptr, {} );
    CHECK( result["echoed"].asBool() );

    // An explicit false hook still refuses (the hook is consulted when set).
    PluginOperatorAdapter gated( descriptor, std::string(), factory,
                                 []() { return false; } );
    const Json::Value refused = gated.execute( Json::Value( Json::objectValue ), nullptr, {} );
    CHECK_FALSE( refused["success"].asBool() );
}

// ---------------------------------------------------------------------------
// UI ownership and untrusted delegate payloads
// ---------------------------------------------------------------------------

TEST_CASE( "unattached plugin menu actions are deleted on release",
           "[mixed][w1_28][ui]" )
{
    if ( !QApplication::instance() )
    {
        static int argc = 1;
        static char argument[] = "test_mixed_swarm_w1_28";
        static char *argv[] = { argument };
        new QApplication( argc, argv );
    }
    auto *action = new QAction( QStringLiteral( "w128" ) );
    QPointer<QAction> guard( action );
    PluginUiHost::instance()->addMenuActions( QStringLiteral( "w128-ui" ), { action } );
    PluginUiHost::instance()->releasePluginUi( QStringLiteral( "w128-ui" ) );
    CHECK( guard.isNull() ); // owned by the host, not leaked
}

TEST_CASE( "a non-object delegate payload cannot kill the delivery thread",
           "[mixed][w1_28][ui]" )
{
    if ( !QApplication::instance() )
    {
        static int argc = 1;
        static char argument[] = "test_mixed_swarm_w1_28";
        static char *argv[] = { argument };
        new QApplication( argc, argv );
    }
    auto &renderer = *PluginUiSchemaRenderer::instance();
    TestShellSink sink;
    renderer.setShellSink( &sink );

    auto delegate = std::make_unique<StringDelegate>();
    StringDelegate *delegatePtr = delegate.get();
    QString error;
    REQUIRE( renderer.attachPluginSchema( QStringLiteral( "w128-uischema" ), buttonSchema(),
                                          std::move( delegate ), error ) );
    QWidget *page = sink.settingsPage;
    REQUIRE( page != nullptr );
    auto *button = page->findChild<QPushButton *>();
    REQUIRE( button != nullptr );
    button->click();
    REQUIRE( QTest::qWaitFor( [ & ]() { return delegatePtr->delivered >= 1; }, 5000 ) );
    // The delivery thread used to call payload.get("state") on the string,
    // which throws Json::LogicError in a thread with no handler.
    for ( int i = 0; i < 10; ++i )
    {
        QApplication::processEvents();
        QTest::qWait( 5 );
    }
    CHECK( renderer.hasPluginUi( QStringLiteral( "w128-uischema" ) ) );
    renderer.releasePluginUi( QStringLiteral( "w128-uischema" ) );
    renderer.setShellSink( nullptr );
}

// ---------------------------------------------------------------------------
// Preflight capability inheritance
// ---------------------------------------------------------------------------

TEST_CASE( "an incomplete inheritance chain marks policies unconsultable",
           "[mixed][w1_28][preflight]" )
{
    sicnu::preflight::CapabilityMirrorProjection mirror;
    Json::Value doc( Json::arrayValue );
    Json::Value entry( Json::objectValue );
    entry["id"] = "w128:dangling";
    entry["extends"] = "w128:missing-parent";
    entry["family"] = "w128_missing_family";
    doc.append( entry );
    mirror.addDocument( doc, "w128.json" );

    // The projection itself stays loadable (a dangling parent is a bounded
    // stop), but the missing inherited policies must not read as "undeclared
    // -> pass": the entry is flagged so the policy gates answer typed.
    CHECK( mirror.healthy() );
    const auto result = mirror.entryForOperator( "w128:dangling", {} );
    CHECK( result.status == sicnu::preflight::FactStatus::Available );
    CHECK( result.variantPoliciesDropped );

    sicnu::preflight::CapabilityMirrorProjection complete;
    Json::Value completeDoc( Json::arrayValue );
    Json::Value family( Json::objectValue );
    family["id"] = "family:w128fam";
    family["kind"] = "family_default";
    family["family"] = "w128fam";
    completeDoc.append( family );
    Json::Value child( Json::objectValue );
    child["id"] = "w128:child";
    child["family"] = "w128fam";
    child["extends"] = "family:w128fam";
    completeDoc.append( child );
    complete.addDocument( completeDoc, "w128-complete.json" );
    CHECK( complete.healthy() );
    const auto resolved = complete.entryForOperator( "w128:child", {} );
    CHECK( resolved.status == sicnu::preflight::FactStatus::Available );
    CHECK_FALSE( resolved.variantPoliciesDropped );
}

TEST_CASE( "an entry whose family default is absent is flagged",
           "[mixed][w1_28][preflight]" )
{
    sicnu::preflight::CapabilityMirrorProjection mirror;
    Json::Value doc( Json::arrayValue );
    Json::Value entry( Json::objectValue );
    entry["id"] = "w128:orphan-family";
    entry["family"] = "w128_absent_default"; // no family:* entry and no extends
    doc.append( entry );
    mirror.addDocument( doc, "w128-orphan.json" );
    CHECK( mirror.healthy() );
    const auto result = mirror.entryForOperator( "w128:orphan-family", {} );
    CHECK( result.status == sicnu::preflight::FactStatus::Available );
    CHECK( result.variantPoliciesDropped );
}
