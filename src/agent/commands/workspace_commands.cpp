// src/agent/commands/workspace_commands.cpp
#include "workspace_commands.h"

#include "../spatial_tools/spatial_tool.h"

#include <algorithm>
#include <memory>

namespace sicnu::agent::commands {

namespace {
constexpr size_t kMaxHistory = 100;
/// Bound on simultaneously OPEN transactions. An open transaction has no
/// applied effects yet (the redo callbacks only run at commit), so one that
/// is never committed is pure leak: the map would grow without bound for
/// the process lifetime. Past the cap the stalest open transaction is
/// evicted — a later commit of it fails cleanly as "unknown transaction",
/// same as committing a never-opened id.
constexpr size_t kMaxOpenTransactions = 100;
}

WorkspaceCommandStack &WorkspaceCommandStack::instance()
{
  static WorkspaceCommandStack stack;
  return stack;
}

QString WorkspaceCommandStack::beginTransaction( const QString &label )
{
  QMutexLocker lock( &mMutex );
  while ( static_cast<size_t>( mOpenTransactions.size() ) >= kMaxOpenTransactions )
  {
    auto oldest = mOpenTransactions.begin();
    for ( auto it = mOpenTransactions.begin(); it != mOpenTransactions.end(); ++it )
      if ( it->order < oldest->order )
        oldest = it;
    mOpenTransactions.erase( oldest );
  }
  const int order = mNextTransactionId++;
  const QString id = QStringLiteral( "txn-%1" ).arg( order );
  Transaction transaction;
  transaction.label = label;
  transaction.order = order;
  mOpenTransactions.insert( id, transaction );
  return id;
}

bool WorkspaceCommandStack::addCommand( const QString &transactionId, WorkspaceCommand command )
{
  QMutexLocker lock( &mMutex );
  auto it = mOpenTransactions.find( transactionId );
  if ( it == mOpenTransactions.end() )
    return false;
  if ( !command.redo || !command.undo )
    return false;
  it->commands.push_back( std::move( command ) );
  return true;
}

bool WorkspaceCommandStack::commit( const QString &transactionId, QString *error )
{
  Transaction transaction;
  {
    QMutexLocker lock( &mMutex );
    auto it = mOpenTransactions.find( transactionId );
    if ( it == mOpenTransactions.end() )
    {
      if ( error )
        *error = QStringLiteral( "unknown transaction '%1'" ).arg( transactionId );
      return false;
    }
    transaction = it.value();
    mOpenTransactions.erase( it );
  }

  for ( auto commandIt = transaction.commands.begin(); commandIt != transaction.commands.end();
        ++commandIt )
  {
    if ( !commandIt->redo() )
    {
      // Best-effort rollback of the commands already applied (reverse order).
      auto applied = commandIt;
      while ( applied != transaction.commands.begin() )
      {
        --applied;
        applied->undo();
      }
      if ( error )
        *error = QStringLiteral( "transaction '%1' failed at '%2'" ).arg( transactionId, commandIt->label );
      return false;
    }
  }

  QMutexLocker lock( &mMutex );
  mRedoStack.clear();
  mUndoStack.push_back( std::move( transaction ) );
  while ( mUndoStack.size() > kMaxHistory )
    mUndoStack.pop_front();
  return true;
}

bool WorkspaceCommandStack::undo()
{
  return undoDetailed() == WorkspaceReplayResult::Applied;
}

WorkspaceReplayResult WorkspaceCommandStack::undoDetailed()
{
  Transaction transaction;
  {
    QMutexLocker lock( &mMutex );
    if ( mUndoStack.empty() )
      return WorkspaceReplayResult::Empty;
    transaction = mUndoStack.back();
    mUndoStack.pop_back();
  }

  // Callbacks run outside the lock, same as commit(): mMutex is not
  // recursive and a callback may re-enter the stack from this thread.
  bool ok = true;
  for ( auto it = transaction.commands.rbegin(); it != transaction.commands.rend(); ++it )
    ok = it->undo() && ok;

  QMutexLocker lock( &mMutex );
  // A partially rolled-back transaction is not a faithful undo, so it must
  // not land on the redo stack as if it were redoable.
  if ( ok )
    mRedoStack.push_back( std::move( transaction ) );
  return ok ? WorkspaceReplayResult::Applied : WorkspaceReplayResult::Failed;
}

bool WorkspaceCommandStack::redo()
{
  return redoDetailed() == WorkspaceReplayResult::Applied;
}

WorkspaceReplayResult WorkspaceCommandStack::redoDetailed()
{
  Transaction transaction;
  {
    QMutexLocker lock( &mMutex );
    if ( mRedoStack.empty() )
      return WorkspaceReplayResult::Empty;
    transaction = mRedoStack.back();
    mRedoStack.pop_back();
  }

  // Callbacks run outside the lock, same as commit() (see undo()).
  bool ok = true;
  for ( auto &command : transaction.commands )
    ok = command.redo() && ok;

  QMutexLocker lock( &mMutex );
  // Mirror of undo(): a partially re-applied transaction must not become
  // undoable.
  if ( ok )
    mUndoStack.push_back( std::move( transaction ) );
  return ok ? WorkspaceReplayResult::Applied : WorkspaceReplayResult::Failed;
}

Json::Value WorkspaceCommandStack::history( int limit ) const
{
  QMutexLocker lock( &mMutex );
  Json::Value history( Json::arrayValue );
  const int count = static_cast<int>( mUndoStack.size() );
  const int start = std::max( 0, count - std::clamp( limit, 1, static_cast<int>( kMaxHistory ) ) );
  for ( int i = count - 1; i >= start; --i )
  {
    Json::Value entry( Json::objectValue );
    entry["label"] = mUndoStack[i].label.toStdString();
    entry["commands"] = static_cast<Json::Int>( mUndoStack[i].commands.size() );
    history.append( entry );
  }
  return history;
}

void WorkspaceCommandStack::clear()
{
  QMutexLocker lock( &mMutex );
  mOpenTransactions.clear();
  mUndoStack.clear();
  mRedoStack.clear();
}

// ---------------------------------------------------------------------------
// workspace:* tools
// ---------------------------------------------------------------------------

namespace {

using sicnu::agent::spatial_tools::SpatialTool;
using sicnu::agent::spatial_tools::SpatialToolRegistry;
using sicnu::agent::spatial_tools::SpatialToolResult;

class WorkspaceUndoTool final : public SpatialTool
{
  public:
    std::string name() const override { return "workspace:undo"; }
    std::string displayName() const override { return "Undo workspace mutation"; }
    std::string description() const override
    {
      return "Undoes the most recent agent/symbology workspace mutation (renderer changes; "
             "layout edits keep their own QGIS-native undo stacks).";
    }
    std::vector<std::string> tags() const override { return { "workspace", "undo", "command" }; }
    Json::Value inputSchema() const override
    {
      // Normalization-canonical shape: the surface projection (tools/list,
      // get_tool_schema, the committed snapshot) adds "properties": {} to
      // property-less schemas while the snapshot's registry leg pins the
      // RAW schema — the two legs only agree when the raw form carries the
      // key already.
      Json::Value schema( Json::objectValue );
      schema["type"] = "object";
      schema["properties"] = Json::Value( Json::objectValue );
      return schema;
    }
    Json::Value outputSchema() const override
    {
      Json::Value schema( Json::objectValue );
      schema["type"] = "object";
      schema["properties"]["undone"] = Json::Value( Json::objectValue );
      return schema;
    }
    SpatialToolResult execute( const Json::Value & ) override
    {
      const WorkspaceReplayResult result = WorkspaceCommandStack::instance().undoDetailed();
      if ( result == WorkspaceReplayResult::Empty )
        return SpatialToolResult::failure( "Nothing to undo", "EMPTY", "runtime", false );
      if ( result == WorkspaceReplayResult::Failed )
        return SpatialToolResult::failure(
          "Undo failed: the transaction was only partially rolled back and has been discarded",
          "UNDO_FAILED", "runtime", false );
      Json::Value out( Json::objectValue );
      out["undone"] = true;
      return SpatialToolResult::ok( out );
    }
};

class WorkspaceRedoTool final : public SpatialTool
{
  public:
    std::string name() const override { return "workspace:redo"; }
    std::string displayName() const override { return "Redo workspace mutation"; }
    std::string description() const override { return "Re-applies the most recently undone mutation."; }
    std::vector<std::string> tags() const override { return { "workspace", "redo", "command" }; }
    Json::Value inputSchema() const override
    {
      // Same normalization-canonical shape as workspace:undo above.
      Json::Value schema( Json::objectValue );
      schema["type"] = "object";
      schema["properties"] = Json::Value( Json::objectValue );
      return schema;
    }
    Json::Value outputSchema() const override
    {
      Json::Value schema( Json::objectValue );
      schema["type"] = "object";
      schema["properties"]["redone"] = Json::Value( Json::objectValue );
      return schema;
    }
    SpatialToolResult execute( const Json::Value & ) override
    {
      const WorkspaceReplayResult result = WorkspaceCommandStack::instance().redoDetailed();
      if ( result == WorkspaceReplayResult::Empty )
        return SpatialToolResult::failure( "Nothing to redo", "EMPTY", "runtime", false );
      if ( result == WorkspaceReplayResult::Failed )
        return SpatialToolResult::failure(
          "Redo failed: the transaction was only partially re-applied and has been discarded",
          "REDO_FAILED", "runtime", false );
      Json::Value out( Json::objectValue );
      out["redone"] = true;
      return SpatialToolResult::ok( out );
    }
};

class WorkspaceHistoryTool final : public SpatialTool
{
  public:
    std::string name() const override { return "workspace:history"; }
    std::string displayName() const override { return "Workspace mutation history"; }
    std::string description() const override { return "Recent undoable mutation labels (bounded)."; }
    std::vector<std::string> tags() const override { return { "workspace", "history" }; }
    Json::Value inputSchema() const override
    {
      Json::Value schema( Json::objectValue );
      schema["type"] = "object";
      Json::Value props( Json::objectValue );
      Json::Value limit( Json::objectValue );
      limit["type"] = "integer";
      props["limit"] = limit;
      schema["properties"] = props;
      return schema;
    }
    Json::Value outputSchema() const override
    {
      Json::Value schema( Json::objectValue );
      schema["type"] = "object";
      schema["properties"]["entries"] = Json::Value( Json::objectValue );
      return schema;
    }
    SpatialToolResult execute( const Json::Value &input ) override
    {
      const int limit = input.isMember( "limit" ) && input["limit"].isInt() ? input["limit"].asInt() : 20;
      Json::Value out( Json::objectValue );
      out["entries"] = WorkspaceCommandStack::instance().history( limit );
      return SpatialToolResult::ok( out );
    }
};

} // namespace

void registerWorkspaceCommandTools()
{
  static const bool registered = [] {
    auto &registry = SpatialToolRegistry::instance();
    registry.registerTool( std::make_shared<WorkspaceUndoTool>() );
    registry.registerTool( std::make_shared<WorkspaceRedoTool>() );
    registry.registerTool( std::make_shared<WorkspaceHistoryTool>() );
    return true;
  }();
  Q_UNUSED( registered );
}

} // namespace sicnu::agent::commands
