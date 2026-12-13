// src/agent/cartography/composition.cpp
#include "composition.h"

#include "../mapspec/mapspec.h"
#include "../mapspec/mapspec_conditions.h"
#include "design_tokens.h"
#include "typography.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace sicnu::agent::cartography {

namespace {

constexpr double kEps = 1e-6;

struct Rect
{
    double x = 0.0;
    double y = 0.0;
    double w = 0.0;
    double h = 0.0;
};

bool sameRect( const Rect &a, const Rect &b )
{
  return std::fabs( a.x - b.x ) <= kEps && std::fabs( a.y - b.y ) <= kEps &&
         std::fabs( a.w - b.w ) <= kEps && std::fabs( a.h - b.h ) <= kEps;
}

bool toRect( const Json::Value &item, Rect &out )
{
  if ( !item.isObject() || !item.isMember( "rect_mm" ) || !item["rect_mm"].isArray() ||
       item["rect_mm"].size() != 4 )
    return false;
  const Json::Value &r = item["rect_mm"];
  if ( !r[0].isNumeric() || !r[1].isNumeric() || !r[2].isNumeric() || !r[3].isNumeric() )
    return false;
  out.x = r[0].asDouble();
  out.y = r[1].asDouble();
  out.w = r[2].asDouble();
  out.h = r[3].asDouble();
  return std::isfinite( out.x ) && std::isfinite( out.y ) &&
         std::isfinite( out.w ) && std::isfinite( out.h ) &&
         out.w > 0 && out.h > 0;
}

void writeRect( Json::Value &item, const Rect &rect )
{
  Json::Value array( Json::arrayValue );
  array.append( rect.x );
  array.append( rect.y );
  array.append( rect.w );
  array.append( rect.h );
  item["rect_mm"] = array;
}

double anchorMargin( const Json::Value &anchor, double marginDefaultMm )
{
  return anchor.isObject() && anchor.isMember( "margin_mm" ) &&
         anchor["margin_mm"].isNumeric() && std::isfinite( anchor["margin_mm"].asDouble() ) &&
         anchor["margin_mm"].asDouble() >= 0
           ? anchor["margin_mm"].asDouble()
           : marginDefaultMm;
}

/// Anchor edge → (x, y) for an item of size w×h on a page W×H.
/// `edge` must already be validated with mapspec::isAnchorEdge.
void anchorPoint( const std::string &edge, double marginMm, double pageW, double pageH,
                  double w, double h, double &x, double &y )
{
  if ( edge == "top-left" )
  {
    x = marginMm;
    y = marginMm;
  }
  else if ( edge == "top-center" )
  {
    x = ( pageW - w ) / 2.0;
    y = marginMm;
  }
  else if ( edge == "top-right" )
  {
    x = pageW - marginMm - w;
    y = marginMm;
  }
  else if ( edge == "center-left" )
  {
    x = marginMm;
    y = ( pageH - h ) / 2.0;
  }
  else if ( edge == "center" )
  {
    x = ( pageW - w ) / 2.0;
    y = ( pageH - h ) / 2.0;
  }
  else if ( edge == "center-right" )
  {
    x = pageW - marginMm - w;
    y = ( pageH - h ) / 2.0;
  }
  else if ( edge == "bottom-left" )
  {
    x = marginMm;
    y = pageH - marginMm - h;
  }
  else if ( edge == "bottom-center" )
  {
    x = ( pageW - w ) / 2.0;
    y = pageH - marginMm - h;
  }
  else // bottom-right
  {
    x = pageW - marginMm - w;
    y = pageH - marginMm - h;
  }
}

/// Outcome of one constraint evaluation during a sweep.
enum class Apply
{
    Satisfied, ///< already holds — nothing written
    Applied,   ///< geometry written this pass
    Blocked,   ///< inputs not usable YET (e.g. rect materialized later by
               ///< fit_content): stays in the sweep, may resolve next pass
    Failed     ///< cannot apply (permanent cause — reported once, the
               ///< constraint leaves the sweep)
};

class Report
{
  public:
    void add( const std::string &key, const std::string &text )
    {
      if ( mSeen.insert( key ).second )
        mNotes.push_back( text );
    }
    const std::vector<std::string> &notes() const { return mNotes; }

  private:
    std::set<std::string> mSeen;
    std::vector<std::string> mNotes;
};

/// One solver constraint in normalized, resolvable form.
struct ConstraintRuntime
{
    std::string cid;
    std::string kind;
    std::vector<Json::Value *> items;   ///< resolvable targets, reference order
    std::vector<std::string> itemIds;
    Json::Value contentMm;              ///< fit_content declared content size (copied)
    Json::Value *textItem = nullptr;    ///< fit_content text_ref source (resolved)
    std::string textRef;                ///< fit_content text_ref item id
    double gap = 0.0;
    std::string edge;
    std::string direction;
    bool disabled = false;              ///< permanent failure — leaves the sweep
    bool blockedInLastPass = false;     ///< inputs not usable yet at fixpoint
    // Platform 7.0 explainable-solve surface (validated upstream; defensive
    // defaults reproduce the v3 all-hard behavior).
    bool isSoft = false;                ///< hardness "soft"
    int priority = 50;                  ///< 0..100
    double weight = 1.0;                ///< 0..1000 (soft only)
    int index = 0;                      ///< canonical declaration index
    int rank = 0;                       ///< canonical order position (set by sortCanonical)
    bool decided = false;               ///< first successful application recorded?
    bool anchorDecided = false;         ///< anchor_wins decision recorded?
    bool rejected = false;              ///< soft: reverted by a higher-ranked constraint
    bool rejectedDecided = false;       ///< first rejection recorded?
    bool failedDecided = false;         ///< first permanent failure recorded? (the
                                        ///  unsat-core restore sweep re-runs the
                                        ///  real passes and must not duplicate the
                                        ///  refusal in the ledger)
    std::string failReason;             ///< permanent-failure cause (page_overflow, …)
};

/// A pending geometry write computed by computeTargets. `page >= 0` marks a
/// page-index write (the one documented non-rect mutation, used only by the
/// page_break kind); `page < 0` writes `target`.
struct TargetWrite
{
    Json::Value *item = nullptr;
    Rect target;
    int page = -1;
    std::string stamp;  ///< page_break provenance written alongside the page
};

class Solver
{
  public:
    Solver( Json::Value &spec, double marginDefaultMm, Report &report )
      : mSpec( spec ), mMargin( marginDefaultMm ), mReport( report ) {}

    // --- bounded pipeline ---------------------------------------------------
    void normalize();     ///< item index in canonical collection order
    void buildRuntimes(); ///< declared constraints → normalized form (#781 aware)
    void sortCanonical(); ///< multi-fixpoint policy: canonical constraint order
    void detectCycles();  ///< leader→follower cycles, diagnosed not absorbed
    void snapshotGeometry(); ///< pre-solve rects for the unsat-core simulation
    void relaxHard();     ///< anchors + clamps + HARD constraints to a fixpoint
    void searchCores();   ///< bounded unsat cores for unsatisfied hard constraints
    void applySofts();    ///< SOFT constraints: priority-desc greedy, rank-aware
    void finalize( CompositionResult &result );
    /// Platform 9.0 scoped re-solve: restrict the run to constraints,
    /// anchors and clamps touching these item ids (empty = whole document).
    void setFocusIds( const std::vector<std::string> &ids )
    {
      mFocusIds.clear();
      for ( const std::string &id : ids )
        mFocusIds.insert( id );
    }

  private:
    Json::Value *findItem( const std::string &id );
    bool resolveAnchors();
    bool clampSizes();
    /// Computes the geometry a constraint wants, WITHOUT writing. `targets`
    /// receives one entry per item the constraint would change (only entries
    /// that differ from the current rect). Returns Blocked/Failed when the
    /// constraint cannot be evaluated; Satisfied when `targets` ends empty
    /// for "already holds" reasons.
    Apply computeTargets( const ConstraintRuntime &c, std::vector<TargetWrite> &targets,
                          std::string *failReason = nullptr ) const;
    /// Writes the computed targets (pure mechanical step).
    static void applyTargets( const std::vector<TargetWrite> &targets );
    /// Full sweep of the active hard constraints (+ anchors + clamps). Returns
    /// true when anything was written. Honors mSimulating (no reports, no
    /// disablement recording beyond runtime state).
    bool sweepHardOnce();
    /// True when `c` currently holds at the live geometry (no writes).
    bool holds( const ConstraintRuntime &c ) const;
    /// Anchor-authority guard: non-fit_content constraints whose follower is
    /// anchor-pinned are disabled with a targeted report (6.0 rule).
    void enforceAnchorAuthority( ConstraintRuntime &c );
    /// Appends a decision, bounded by kMaxDecisions (overflow noted once).
    void decide( const ConstraintRuntime &c, const std::string &outcome,
                 const std::string &reason, bool recordAlways = false );

    struct RectSnapshot
    {
        Json::Value *item = nullptr;
        Json::Value rect;   ///< deep copy of the item's rect_mm (or null)
        Json::Value page;   ///< deep copy of the item's page (or null) — the
                            ///  page_break kind writes this field, so the
                            ///  #864 rollback must restore it too, or a
                            ///  rolled-back layout lands on the wrong page
        Json::Value pageBreakStamp; ///< deep copy of page_break_applied_by (or null)
    };
    void saveRects( std::vector<RectSnapshot> &out ) const;
    void restoreRects( const std::vector<RectSnapshot> &snapshots ) const;

    Json::Value &mSpec;
    double mMargin = 0.0;
    Report &mReport;

    double mPageW = 297.0;
    double mPageH = 210.0;

    std::map<std::string, std::pair<std::string, int>> mById;

    std::vector<ConstraintRuntime> mConstraints;
    int mArityFailuresHard = 0;
    int mArityFailuresSoft = 0;
    int mPasses = 0;
    int mSoftPasses = 0;
    bool mConverged = true;
    bool mSoftsExhaustedBudget = false;
    std::set<std::string> mAnchorIds;
    std::set<std::string> mClampedIds;

    // Decisions ledger (bounded) + simulation mode guard.
    std::vector<CompositionDecision> mDecisions;
    bool mDecisionsTruncated = false;
    bool mSimulating = false;
    int mSimulations = 0;

    // Unsat-core search output.
    Json::Value mUnsatCores = Json::Value( Json::arrayValue );

    // Pre-solve geometry snapshot for the unsat-core simulation.
    std::vector<RectSnapshot> mPreSolveRects;

    // Platform 8.0: page index → height (mm); page bottoms for the
    // page-aware pin evidence on keep_with / avoid_overlap.
    std::map<int, double> mPageHeights;

    // R16-D T08 WP-6: page index → width (mm). The compiler honors
    // per-page sizes from pages[]; anchors must resolve against the
    // item's own page, not page-0 geometry.
    std::map<int, double> mPageWidths;

    // Platform 9.0: scoped re-solve focus (empty = whole document).
    std::set<std::string> mFocusIds;

    // Platform 9.0: per-pass trace being collected (borrowed from the
    // pipeline driver; null outside relaxHard).
    std::vector<CompositionTraceEntry> *mTrace = nullptr;
    std::vector<CompositionTraceEntry> mPassesTrace;
    std::vector<CompositionOscillation> mOscillations;

    /// Bottom (max y) of the page `item` is declared on.
    double pageBottomFor( const Json::Value *item ) const
    {
      const int page =
        item && ( *item ).isObject() && ( *item ).isMember( "page" ) &&
            ( *item )["page"].isInt()
          ? ( *item )["page"].asInt()
          : 0;
      const auto it = mPageHeights.find( page );
      return it != mPageHeights.end() ? it->second : mPageH;
    }

    /// Right edge (max x) of the page `item` is declared on.
    double pageWidthFor( const Json::Value *item ) const
    {
      const int page =
        item && ( *item ).isObject() && ( *item ).isMember( "page" ) &&
            ( *item )["page"].isInt()
          ? ( *item )["page"].asInt()
          : 0;
      const auto it = mPageWidths.find( page );
      return it != mPageWidths.end() ? it->second : mPageW;
    }

    /// True when the whole rect stays on the page declared by `item`.
    bool rectWithinPage( const Json::Value *item, const Rect &rect ) const
    {
      return rect.x >= -kEps && rect.y >= -kEps &&
             rect.x + rect.w <= pageWidthFor( item ) + kEps &&
             rect.y + rect.h <= pageBottomFor( item ) + kEps;
    }
};

Json::Value *Solver::findItem( const std::string &id )
{
  const auto it = mById.find( id );
  if ( it == mById.end() )
    return nullptr;
  return &mSpec[it->second.first][it->second.second];
}

void Solver::normalize()
{
  if ( mSpec.isObject() && mSpec.isMember( "page" ) && mSpec["page"].isObject() &&
       mSpec["page"].isMember( "width_mm" ) && mSpec["page"]["width_mm"].isNumeric() &&
       mSpec["page"].isMember( "height_mm" ) && mSpec["page"]["height_mm"].isNumeric() )
  {
    mPageW = mSpec["page"]["width_mm"].asDouble();
    mPageH = mSpec["page"]["height_mm"].asDouble();
  }
  // Platform 8.0: page bottoms for the page-aware pin evidence. rect_mm y is
  // per-page (the compiler moves items with page-relative positions), so a
  // follower's bottom bound is the height of ITS declared page.
  mPageHeights.clear();
  mPageHeights[0] = mPageH;
  mPageWidths.clear();
  mPageWidths[0] = mPageW;
  if ( mSpec.isObject() && mSpec.isMember( "pages" ) && mSpec["pages"].isArray() )
  {
    for ( Json::Value::ArrayIndex i = 0; i < mSpec["pages"].size(); ++i )
    {
      const Json::Value &page = mSpec["pages"][i];
      if ( page.isObject() && page.isMember( "height_mm" ) && page["height_mm"].isNumeric() )
        mPageHeights[static_cast<int>( i ) + 1] = page["height_mm"].asDouble();
      else
        mPageHeights[static_cast<int>( i ) + 1] = mPageH;
      if ( page.isObject() && page.isMember( "width_mm" ) && page["width_mm"].isNumeric() )
        mPageWidths[static_cast<int>( i ) + 1] = page["width_mm"].asDouble();
      else
        mPageWidths[static_cast<int>( i ) + 1] = mPageW;
    }
  }
  for ( int c = 0; c < mapspec::kCollectionCount; ++c )
  {
    const char *collection = mapspec::kCollections[c];
    if ( !mSpec.isMember( collection ) || !mSpec[collection].isArray() )
      continue;
    for ( Json::Value::ArrayIndex i = 0; i < mSpec[collection].size(); ++i )
    {
      const Json::Value &item = mSpec[collection][i];
      if ( !item.isObject() || !item.isMember( "id" ) || !item["id"].isString() )
        continue;
      mById.emplace( item["id"].asString(),
                     std::make_pair( std::string( collection ), static_cast<int>( i ) ) );
    }
  }
  if ( mSpec.isMember( "items" ) && mSpec["items"].isArray() )
  {
    for ( Json::Value::ArrayIndex i = 0; i < mSpec["items"].size(); ++i )
    {
      const Json::Value &item = mSpec["items"][i];
      if ( !item.isObject() || !item.isMember( "id" ) || !item["id"].isString() )
        continue;
      mById.emplace( item["id"].asString(),
                     std::make_pair( std::string( "items" ), static_cast<int>( i ) ) );
    }
  }
}

void Solver::buildRuntimes()
{
  const Json::Value constraints = mSpec.get( "constraints", Json::Value( Json::arrayValue ) );
  if ( !constraints.isArray() )
    return;
  int declaredIndex = 0;
  for ( const auto &constraint : constraints )
  {
    if ( !constraint.isObject() || !constraint.isMember( "kind" ) ||
         !constraint["kind"].isString() || !constraint.isMember( "items" ) ||
         !constraint["items"].isArray() )
      continue;
    const std::string kind = constraint["kind"].asString();
    if ( !mapspec::isConstraintKind( kind ) )
      continue; // legacy/free-form constraint items (e.g. frame_style) are not solver input
    // Platform 9.0 scoped re-solve: constraints that touch none of the focus
    // items leave the runtimes entirely (anchors/clamps restrict likewise).
    if ( !mFocusIds.empty() )
    {
      bool touchesFocus = false;
      for ( const auto &reference : constraint["items"] )
        touchesFocus =
          touchesFocus || ( reference.isString() && mFocusIds.count( reference.asString() ) > 0 );
      if ( !touchesFocus )
        continue;
    }
    // Review P2: id-less constraints share `kind` as cid and duplicate ids
    // are legal documents — synthesize a unique identity so per-constraint
    // reports can never silently collapse into one deduped entry.
    std::string cid = kind;
    if ( constraint.isMember( "id" ) && constraint["id"].isString() &&
         !constraint["id"].asString().empty() )
      cid = constraint["id"].asString();
    else
      cid = kind + "#" + std::to_string( declaredIndex );
    const int canonicalIndex = declaredIndex;
    ++declaredIndex;
    // Issue #781: arity must know the kind — fit_content is a legal
    // single-item constraint, page_break re-pages a single item.
    const int requiredItems = ( kind == "fit_content" || kind == "page_break" ) ? 1 : 2;

    ConstraintRuntime runtime;
    runtime.cid = cid;
    runtime.kind = kind;
    runtime.index = canonicalIndex;
    runtime.contentMm = constraint.get( "content_mm", Json::Value() );
    // Platform 9.0: text-driven sizing — content may be derived from a
    // referenced text item at solve time (deterministic typography model).
    // Explicit content_mm keeps precedence; validation enforces that at
    // least one of the two is present.
    if ( constraint.isMember( "text_ref" ) && constraint["text_ref"].isString() )
      runtime.textRef = constraint["text_ref"].asString();
    // v4 hardness/priority/weight: validated upstream (validateMapSpec);
    // here they are read defensively — anything malformed falls back to the
    // v3 defaults instead of inventing semantics.
    if ( constraint.isMember( "hardness" ) && constraint["hardness"].isString() &&
         mapspec::isConstraintHardness( constraint["hardness"].asString() ) )
      runtime.isSoft = constraint["hardness"].asString() == "soft";
    if ( constraint.isMember( "priority" ) && constraint["priority"].isInt() &&
         constraint["priority"].asInt() >= 0 && constraint["priority"].asInt() <= 100 )
      runtime.priority = constraint["priority"].asInt();
    if ( runtime.isSoft && constraint.isMember( "weight" ) && constraint["weight"].isNumeric() &&
         constraint["weight"].asDouble() >= 0 && constraint["weight"].asDouble() <= 1000 )
      runtime.weight = constraint["weight"].asDouble();
    for ( const auto &reference : constraint["items"] )
    {
      if ( !reference.isString() )
        continue;
      runtime.itemIds.push_back( reference.asString() );
      if ( Json::Value *item = findItem( reference.asString() ) )
        runtime.items.push_back( item );
    }
    if ( !runtime.textRef.empty() )
      runtime.textItem = findItem( runtime.textRef );
    if ( static_cast<int>( runtime.items.size() ) < requiredItems )
    {
      mReport.add( cid + "|arity",
                   cid + ": fewer than " + std::to_string( requiredItems ) + " resolvable items" );
      if ( runtime.isSoft )
        ++mArityFailuresSoft;
      else
        ++mArityFailuresHard;
      continue;
    }
    runtime.gap = mMargin;
    if ( constraint.isMember( "gap_mm" ) && constraint["gap_mm"].isNumeric() )
      runtime.gap = constraint["gap_mm"].asDouble();
    // R1-agent-P2-02 (#1931): jsoncpp's asString() throws on a non-string
    // member; a numeric "edge"/"direction" used to escape the tool boundary.
    const Json::Value &edgeValue = constraint.get( "edge", Json::Value( "" ) );
    const Json::Value &directionValue = constraint.get( "direction", Json::Value( "" ) );
    runtime.edge = edgeValue.isString() ? edgeValue.asString() : std::string();
    runtime.direction = directionValue.isString() ? directionValue.asString() : std::string();
    mConstraints.push_back( std::move( runtime ) );
  }
}

void Solver::sortCanonical()
{
  // Multi-fixpoint policy: the solver's chosen fixpoint must not depend on
  // declaration order. Constraints are totally ordered by
  // (hard before soft, priority desc, weight desc, canonical index asc);
  // std::stable_sort with the full key makes the order total and the whole
  // pipeline a pure function of the document.
  std::stable_sort( mConstraints.begin(), mConstraints.end(),
                    []( const ConstraintRuntime &a, const ConstraintRuntime &b ) {
                      if ( a.isSoft != b.isSoft )
                        return !a.isSoft;
                      if ( a.priority != b.priority )
                        return a.priority > b.priority;
                      if ( std::fabs( a.weight - b.weight ) > kEps )
                        return a.weight > b.weight;
                      return a.index < b.index;
                    } );
  for ( int i = 0; i < static_cast<int>( mConstraints.size() ); ++i )
    mConstraints[i].rank = i;
}

void Solver::detectCycles()
{
  // Leader → follower write edges over positional constraints. A cycle means
  // constraints fight over the same geometry: relaxation stays bounded, and
  // the cycle is diagnosed instead of silently absorbed. fit_content writes
  // only its own item's size, distribute fixes endpoints, and page_break
  // writes a page index (not position), so none can participate in a
  // positional cycle.
  std::map<std::string, std::set<std::string>> adjacency;
  for ( const auto &c : mConstraints )
  {
    if ( c.kind == "fit_content" || c.kind == "distribute" || c.kind == "page_break" )
      continue;
    if ( c.kind == "stack" )
    {
      for ( int i = 1; i < static_cast<int>( c.itemIds.size() ); ++i )
        adjacency[c.itemIds[i - 1]].insert( c.itemIds[i] );
    }
    else if ( c.itemIds.size() >= 2 )
    {
      for ( int i = 1; i < static_cast<int>( c.itemIds.size() ); ++i )
        adjacency[c.itemIds[0]].insert( c.itemIds[i] );
    }
  }

  // Self-reachability (bounded BFS per node over the small constraint graph):
  // a node is on a cycle exactly when it can reach itself.
  std::set<std::string> cyclic;
  for ( const auto &entry : adjacency )
  {
    const std::string &node = entry.first;
    // `visited` deliberately does NOT contain node: node must stay
    // enqueue-able so the "came back to node" test below can fire.
    std::set<std::string> visited;
    std::vector<std::string> queue( entry.second.begin(), entry.second.end() );
    bool reachesSelf = false;
    for ( int head = 0; head < static_cast<int>( queue.size() ); ++head )
    {
      const std::string current = queue[head];
      if ( current == node )
      {
        reachesSelf = true;
        break;
      }
      if ( !visited.insert( current ).second )
        continue;
      const auto it = adjacency.find( current );
      if ( it != adjacency.end() )
        for ( const std::string &next : it->second )
          if ( !visited.count( next ) )
            queue.push_back( next );
    }
    if ( reachesSelf )
      cyclic.insert( node );
  }

  if ( cyclic.empty() )
    return;
  std::string nodes;
  for ( const std::string &node : cyclic )
    nodes += ( nodes.empty() ? "" : ", " ) + node;

  // #2336: a cycle built purely of strict positional-order constraints is
  // unsatisfiable by construction — each application strictly moves the
  // follower along one axis, so following the chain around the cycle demands
  // a coordinate strictly exceed itself. Before the sweep's page-overflow
  // guard existed, such fights exhausted the pass budget and rolled back
  // (#864). With the guard, the fighters instead disable themselves one by
  // one as the descent hits the page edge — and because nothing can write
  // any more, the relaxation declares CONVERGENCE at the corrupted
  // mid-descent geometry and the rollback never engages. Disable those
  // cycle members up front, exactly like anchor conflicts are disabled: the
  // remainder converges honestly, the declared geometry survives, and every
  // cyclic constraint is reported as a violation carrying the cycle itself
  // as the reason — diagnosed, not absorbed.
  //
  // Scope is deliberately narrow: align/match_width/match_height cycles are
  // equality constraints (a mutual align-top pair converges at a shared y)
  // and must never be disabled; mixed cycles keep the bounded-fight
  // behaviour. Only when every constraint touching the cyclic nodes is a
  // strict positional-order kind is the cycle unsatisfiable by construction.
  const auto isStrictPositional = []( const std::string &kind ) {
    return kind == "above" || kind == "below" || kind == "left_of" || kind == "right_of" ||
           kind == "stack";
  };
  bool strictOnly = false;
  for ( const auto &c : mConstraints )
  {
    if ( c.kind == "fit_content" || c.kind == "distribute" || c.kind == "page_break" )
      continue;
    bool touches = false;
    for ( const std::string &id : c.itemIds )
      touches = touches || cyclic.count( id ) > 0;
    if ( touches && isStrictPositional( c.kind ) )
      strictOnly = true;
    else if ( touches )
    {
      strictOnly = false;
      break;
    }
  }

  for ( auto &c : mConstraints )
  {
    if ( c.kind == "fit_content" || c.kind == "distribute" )
      continue;
    bool touchesCycle = false;
    for ( const std::string &id : c.itemIds )
      touchesCycle = touchesCycle || cyclic.count( id ) > 0;
    if ( touchesCycle )
    {
      if ( strictOnly )
      {
        c.disabled = true;
        c.failReason = "participates in a cyclic dependency (" + nodes + ")";
      }
      mReport.add( c.cid + "|cycle",
                   c.cid + ": participates in a cyclic constraint dependency (" + nodes +
                     "); residual violations are reported, not absorbed" );
      decide( c, "cycle", strictOnly ? c.failReason
                                     : "participates in a cyclic dependency (" + nodes + ")" );
    }
  }
}

bool Solver::resolveAnchors()
{
  bool wrote = false;
  std::vector<std::string> allCollections;
  for ( int c = 0; c < mapspec::kCollectionCount; ++c )
    allCollections.push_back( mapspec::kCollections[c] );
  allCollections.push_back( "items" );
  for ( const auto &collection : allCollections )
  {
    if ( !mSpec.isMember( collection ) || !mSpec[collection].isArray() )
      continue;
    for ( Json::Value::ArrayIndex i = 0; i < mSpec[collection].size(); ++i )
    {
      Json::Value &item = mSpec[collection][i];
      if ( !item.isObject() || !item.isMember( "anchor" ) || !item["anchor"].isObject() )
        continue;
      // Scoped re-solve: anchors WRITE focus items only, but every resolved
      // anchor still joins mAnchorIds so anchor authority also wins for
      // constraints reaching a non-focus anchored item.
      const bool focusRestricted =
        !mFocusIds.empty() &&
        ( !item.isMember( "id" ) || !item["id"].isString() ||
          !mFocusIds.count( item["id"].asString() ) );
      const Json::Value &anchor = item["anchor"];
      if ( !anchor.isMember( "edge" ) || !anchor["edge"].isString() )
        continue;
      const std::string id = item.isMember( "id" ) && item["id"].isString()
                               ? item["id"].asString()
                               : std::string();
      Rect rect;
      if ( !toRect( item, rect ) )
      {
        // Size-less items: use min_size_mm when declared so the anchor still
        // resolves; otherwise report.
        if ( item.isMember( "min_size_mm" ) && item["min_size_mm"].isArray() &&
             item["min_size_mm"].size() == 2 && item["min_size_mm"][0].isNumeric() &&
             item["min_size_mm"][1].isNumeric() )
        {
          rect.w = item["min_size_mm"][0].asDouble();
          rect.h = item["min_size_mm"][1].asDouble();
        }
        else
        {
          mReport.add( id + "|anchor-no-size", id + ": anchor needs rect_mm or min_size_mm" );
          continue;
        }
      }
      const std::string edge = anchor["edge"].asString();
      if ( !mapspec::isAnchorEdge( edge ) )
      {
        mReport.add( id + "|anchor-edge", id + ": unknown anchor edge '" + edge + "'" );
        continue;
      }
      double x = 0.0;
      double y = 0.0;
      // Anchors resolve against the geometry of the page the item is
      // declared on (pages[] may carry per-page sizes; page-0 fallback).
      const int anchorPage =
        item.isMember( "page" ) && item["page"].isInt() ? item["page"].asInt() : 0;
      const auto pageWIt = mPageWidths.find( anchorPage );
      const double pageW = pageWIt != mPageWidths.end() ? pageWIt->second : mPageW;
      const auto pageHIt = mPageHeights.find( anchorPage );
      const double pageH = pageHIt != mPageHeights.end() ? pageHIt->second : mPageH;
      anchorPoint( edge, anchorMargin( anchor, mMargin ), pageW, pageH, rect.w, rect.h, x, y );
      if ( x < 0 || y < 0 || x + rect.w > pageW || y + rect.h > pageH )
      {
        // Reported, never written: writing an off-page rect would make the
        // repair loop clamp and re-pin forever.
        mReport.add( id + "|anchor-off-page",
                     id + ": anchor '" + edge + "' cannot place the item inside "
                     "the page (size " + std::to_string( rect.w ) + "×" +
                     std::to_string( rect.h ) + " mm)" );
        continue;
      }
      const Rect target{ x, y, rect.w, rect.h };
      if ( !sameRect( rect, target ) )
      {
        if ( focusRestricted )
        {
          mAnchorIds.insert( id );
          continue;
        }
        rect.x = x;
        rect.y = y;
        writeRect( item, rect );
        wrote = true;
      }
      mAnchorIds.insert( id );
    }
  }
  return wrote;
}

bool Solver::clampSizes()
{
  bool wrote = false;
  std::vector<std::string> allCollections;
  for ( int c = 0; c < mapspec::kCollectionCount; ++c )
    allCollections.push_back( mapspec::kCollections[c] );
  allCollections.push_back( "items" );
  for ( const auto &collection : allCollections )
  {
    if ( !mSpec.isMember( collection ) || !mSpec[collection].isArray() )
      continue;
    for ( Json::Value::ArrayIndex i = 0; i < mSpec[collection].size(); ++i )
    {
      Json::Value &item = mSpec[collection][i];
      if ( !item.isObject() )
        continue;
      // Scoped re-solve: clamps apply to focus items only.
      if ( !mFocusIds.empty() &&
           ( !item.isMember( "id" ) || !item["id"].isString() ||
             !mFocusIds.count( item["id"].asString() ) ) )
        continue;
      Rect rect;
      if ( !toRect( item, rect ) )
        continue;
      const Json::Value &minSize = item.get( "min_size_mm", Json::Value() );
      const Json::Value &maxSize = item.get( "max_size_mm", Json::Value() );
      Rect clamped = rect;
      if ( minSize.isArray() && minSize.size() == 2 &&
           minSize[0].isNumeric() && minSize[1].isNumeric() &&
           std::isfinite( minSize[0].asDouble() ) && std::isfinite( minSize[1].asDouble() ) )
      {
        clamped.w = std::max( clamped.w, minSize[0].asDouble() );
        clamped.h = std::max( clamped.h, minSize[1].asDouble() );
      }
      if ( maxSize.isArray() && maxSize.size() == 2 &&
           maxSize[0].isNumeric() && maxSize[1].isNumeric() &&
           std::isfinite( maxSize[0].asDouble() ) && std::isfinite( maxSize[1].asDouble() ) )
      {
        clamped.w = std::min( clamped.w, maxSize[0].asDouble() );
        clamped.h = std::min( clamped.h, maxSize[1].asDouble() );
      }
      if ( std::fabs( clamped.w - rect.w ) > kEps || std::fabs( clamped.h - rect.h ) > kEps )
      {
        // Keep the origin: clamping grows/shrinks from the top-left corner.
        // Bottom/right-anchored items should declare the anchor instead of
        // relying on clamp edge behavior.
        clamped.x = rect.x;
        clamped.y = rect.y;
        writeRect( item, clamped );
        if ( item.isMember( "id" ) && item["id"].isString() )
          mClampedIds.insert( item["id"].asString() );
        wrote = true;
      }
    }
  }
  return wrote;
}

Apply Solver::computeTargets( const ConstraintRuntime &c, std::vector<TargetWrite> &targets,
                              std::string *failReason ) const
{
  const std::string &kind = c.kind;
  const std::string &edge = c.edge;
  const std::string &direction = c.direction;
  const double gap = c.gap;
  auto rectOf = []( const Json::Value *item, Rect &out ) { return toRect( *item, out ); };
  auto push = [ &targets ]( Json::Value *item, const Rect &target ) {
    targets.push_back( { item, target } );
  };

  if ( kind == "align" )
  {
    Rect leader;
    if ( !rectOf( c.items[0], leader ) )
      return Apply::Blocked;
    if ( edge != "top" && edge != "bottom" && edge != "left" && edge != "right" )
    {
      if ( failReason )
        *failReason = "unknown align edge '" + edge + "'";
      return Apply::Failed;
    }
    for ( int i = 1; i < static_cast<int>( c.items.size() ); ++i )
    {
      Rect rect;
      if ( !rectOf( c.items[i], rect ) )
        return Apply::Blocked;
      Rect target = rect;
      if ( edge == "top" )
        target.y = leader.y;
      else if ( edge == "bottom" )
        target.y = leader.y + leader.h - rect.h;
      else if ( edge == "left" )
        target.x = leader.x;
      else
        target.x = leader.x + leader.w - rect.w;
      if ( !sameRect( rect, target ) )
        push( c.items[i], target );
    }
    return targets.empty() ? Apply::Satisfied : Apply::Applied;
  }

  if ( kind == "match_width" || kind == "match_height" )
  {
    Rect leader;
    if ( !rectOf( c.items[0], leader ) )
      return Apply::Blocked;
    for ( int i = 1; i < static_cast<int>( c.items.size() ); ++i )
    {
      Rect rect;
      if ( !rectOf( c.items[i], rect ) )
        return Apply::Blocked;
      Rect target = rect;
      if ( kind == "match_width" )
        target.w = leader.w;
      else
        target.h = leader.h;
      const Json::Value &minSize = c.items[i]->get( "min_size_mm", Json::Value() );
      const Json::Value &maxSize = c.items[i]->get( "max_size_mm", Json::Value() );
      if ( minSize.isArray() && minSize.size() == 2 )
      {
        if ( kind == "match_width" && minSize[0].isNumeric() && std::isfinite( minSize[0].asDouble() ) )
          target.w = std::max( target.w, minSize[0].asDouble() );
        else if ( kind == "match_height" && minSize[1].isNumeric() && std::isfinite( minSize[1].asDouble() ) )
          target.h = std::max( target.h, minSize[1].asDouble() );
      }
      if ( maxSize.isArray() && maxSize.size() == 2 )
      {
        if ( kind == "match_width" && maxSize[0].isNumeric() && std::isfinite( maxSize[0].asDouble() ) )
          target.w = std::min( target.w, maxSize[0].asDouble() );
        else if ( kind == "match_height" && maxSize[1].isNumeric() && std::isfinite( maxSize[1].asDouble() ) )
          target.h = std::min( target.h, maxSize[1].asDouble() );
      }
      if ( !sameRect( rect, target ) )
        push( c.items[i], target );
    }
    return targets.empty() ? Apply::Satisfied : Apply::Applied;
  }

  if ( kind == "stack" )
  {
    Rect leader;
    if ( !rectOf( c.items[0], leader ) )
      return Apply::Blocked;
    if ( direction != "below" && direction != "above" && direction != "left_of" &&
         direction != "right_of" )
    {
      if ( failReason )
        *failReason = "unknown stack direction '" + direction + "'";
      return Apply::Failed;
    }
    Rect previous = leader;
    for ( int i = 1; i < static_cast<int>( c.items.size() ); ++i )
    {
      Rect rect;
      if ( !rectOf( c.items[i], rect ) )
        return Apply::Blocked;
      Rect target = rect;
      if ( direction == "below" )
      {
        target.y = previous.y + previous.h + gap;
        target.x = leader.x;
      }
      else if ( direction == "above" )
      {
        target.y = previous.y - gap - rect.h;
        target.x = leader.x;
      }
      else if ( direction == "right_of" )
      {
        target.x = previous.x + previous.w + gap;
        target.y = leader.y;
      }
      else // left_of
      {
        target.x = previous.x - gap - rect.w;
        target.y = leader.y;
      }
      if ( !sameRect( rect, target ) )
      {
        if ( !rectWithinPage( c.items[i], target ) )
        {
          if ( failReason )
            *failReason = "page_overflow: stack would place '" + c.itemIds[i] +
                          "' outside its page";
          return Apply::Failed;
        }
        push( c.items[i], target );
      }
      previous = target;
    }
    return targets.empty() ? Apply::Satisfied : Apply::Applied;
  }

  if ( kind == "distribute" )
  {
    // Even spacing between the first and last item along the direction.
    Rect first;
    Rect last;
    if ( !rectOf( c.items.front(), first ) || !rectOf( c.items.back(), last ) )
      return Apply::Blocked;
    if ( direction != "horizontal" && direction != "vertical" )
    {
      if ( failReason )
        *failReason = "unknown distribute direction '" + direction + "'";
      return Apply::Failed;
    }
    const int count = static_cast<int>( c.items.size() );
    if ( direction == "horizontal" )
    {
      // swarm-review AG-M-7: the equal measure of a distribution is the GAP
      // between consecutive items, so the intermediate widths must come out of
      // the span before it is divided. The old (last.x - first.right)/(count-1)
      // step ignored them, so items of unequal width were over-spread into
      // each other while the constraint still reported Satisfied.
      double intermediateWidth = 0.0;
      for ( int i = 1; i < count - 1; ++i )
      {
        Rect rect;
        if ( rectOf( c.items[i], rect ) )
          intermediateWidth += rect.w;
      }
      // R1-agent-P2-02 / F-S-agent-cartography-02-02 (#2163): when the span
      // cannot hold the intermediate items, clamping the gap to 0 stacked them
      // on the last item while the constraint still reported Satisfied. A
      // distribution that does not fit is a failed constraint.
      const double span = last.x - ( first.x + first.w ) - intermediateWidth;
      if ( span < 0.0 )
      {
        if ( failReason )
          *failReason = "distribute span is too small for the intermediate items";
        return Apply::Failed;
      }
      const double gap = span / std::max( 1, count - 1 );
      double cursor = first.x + first.w + gap;
      for ( int i = 1; i < count - 1; ++i )
      {
        Rect rect;
        if ( !rectOf( c.items[i], rect ) )
          continue;
        Rect target = rect;
        target.x = cursor;
        if ( !sameRect( rect, target ) )
          push( c.items[i], target );
        cursor += rect.w + gap;
      }
    }
    else
    {
      double intermediateHeight = 0.0;
      for ( int i = 1; i < count - 1; ++i )
      {
        Rect rect;
        if ( rectOf( c.items[i], rect ) )
          intermediateHeight += rect.h;
      }
      // Same fit requirement as the horizontal branch above.
      const double span = last.y - ( first.y + first.h ) - intermediateHeight;
      if ( span < 0.0 )
      {
        if ( failReason )
          *failReason = "distribute span is too small for the intermediate items";
        return Apply::Failed;
      }
      const double gap = span / std::max( 1, count - 1 );
      double cursor = first.y + first.h + gap;
      for ( int i = 1; i < count - 1; ++i )
      {
        Rect rect;
        if ( !rectOf( c.items[i], rect ) )
          continue;
        Rect target = rect;
        target.y = cursor;
        if ( !sameRect( rect, target ) )
          push( c.items[i], target );
        cursor += rect.h + gap;
      }
    }
    return targets.empty() ? Apply::Satisfied : Apply::Applied;
  }

  if ( kind == "below" || kind == "above" || kind == "left_of" || kind == "right_of" )
  {
    // v3 relative placement: items = [target, follower] + optional gap_mm.
    Rect targetRect;
    Rect follower;
    if ( !rectOf( c.items[0], targetRect ) || !rectOf( c.items[1], follower ) )
      return Apply::Blocked;
    Rect result = follower;
    if ( kind == "below" )
    {
      result.x = targetRect.x;
      result.y = targetRect.y + targetRect.h + gap;
    }
    else if ( kind == "above" )
    {
      result.x = targetRect.x;
      result.y = targetRect.y - gap - follower.h;
    }
    else if ( kind == "right_of" )
    {
      result.x = targetRect.x + targetRect.w + gap;
      result.y = targetRect.y;
    }
    else // left_of
    {
      result.x = targetRect.x - gap - follower.w;
      result.y = targetRect.y;
    }
    if ( sameRect( follower, result ) )
      return Apply::Satisfied;
    if ( !rectWithinPage( c.items[1], result ) )
    {
      if ( failReason )
        *failReason = "page_overflow: " + kind + " would place '" + c.itemIds[1] +
                      "' outside its page";
      return Apply::Failed;
    }
    push( c.items[1], result );
    return Apply::Applied;
  }

  if ( kind == "inside" )
  {
    // items = [container, content]: center the content inside the
    // container, clamped to stay within it.
    Rect container;
    Rect content;
    if ( !rectOf( c.items[0], container ) || !rectOf( c.items[1], content ) )
      return Apply::Blocked;
    Rect result = content;
    result.x = container.x + ( container.w - content.w ) / 2.0;
    result.y = container.y + ( container.h - content.h ) / 2.0;
    result.x = std::max( container.x, std::min( result.x, container.x + container.w - content.w ) );
    result.y = std::max( container.y, std::min( result.y, container.y + container.h - content.h ) );
    if ( sameRect( content, result ) )
      return Apply::Satisfied;
    push( c.items[1], result );
    return Apply::Applied;
  }

  if ( kind == "keep_with" )
  {
    // items = [anchor, companion]: pin the companion directly below the
    // anchor with the gap, preserving its horizontal position.
    Rect anchorRect;
    Rect companion;
    if ( !rectOf( c.items[0], anchorRect ) || !rectOf( c.items[1], companion ) )
      return Apply::Blocked;
    Rect result = companion;
    result.y = anchorRect.y + anchorRect.h + gap;
    // Platform 8.0 page-aware evidence: a pin that would push the companion
    // past its own page bottom is refused with an explicit reason instead of
    // silently producing off-page geometry (MAP_OFF_PAGE would only find it
    // later, with no provenance).
    const double pageBottom = pageBottomFor( c.items[1] );
    if ( result.y + result.h > pageBottom + kEps )
    {
      if ( failReason )
        *failReason = "page_overflow: pinning '" + c.itemIds[1] + "' below '" +
                      c.itemIds[0] + "' would end at y=" +
                      std::to_string( result.y + result.h ) +
                      " mm, past the page bottom (" + std::to_string( pageBottom ) + " mm)";
      return Apply::Failed;
    }
    if ( sameRect( companion, result ) )
      return Apply::Satisfied;
    push( c.items[1], result );
    return Apply::Applied;
  }

  if ( kind == "avoid_overlap" )
  {
    // items = [keeper, mover]: when they intersect, the mover is pushed
    // below the keeper by the gap (deterministic resolution direction).
    Rect keeper;
    Rect mover;
    if ( !rectOf( c.items[0], keeper ) || !rectOf( c.items[1], mover ) )
      return Apply::Blocked;
    const bool overlaps = mover.x < keeper.x + keeper.w && keeper.x < mover.x + mover.w &&
                          mover.y < keeper.y + keeper.h && keeper.y < mover.y + mover.h;
    if ( !overlaps )
      return Apply::Satisfied;
    Rect result = mover;
    result.y = keeper.y + keeper.h + gap;
    // Platform 8.0 page-aware evidence: same contract as keep_with — the
    // deterministic push-down direction is refused when it would leave the
    // mover's declared page, never silently applied.
    const double pageBottom = pageBottomFor( c.items[1] );
    if ( result.y + result.h > pageBottom + kEps )
    {
      if ( failReason )
        *failReason = "page_overflow: clearing '" + c.itemIds[1] + "' below '" +
                      c.itemIds[0] + "' would end at y=" +
                      std::to_string( result.y + result.h ) +
                      " mm, past the page bottom (" + std::to_string( pageBottom ) + " mm)";
      return Apply::Failed;
    }
    if ( sameRect( mover, result ) )
      return Apply::Satisfied;
    push( c.items[1], result );
    return Apply::Applied;
  }

  if ( kind == "fit_content" )
  {
    // items = [item] with content_mm [w, h]: resize the item to its
    // declared content size clamped by min/max_size_mm. Single-item
    // relative constraint (target + declared content).
    Rect leader;
    if ( !rectOf( c.items[0], leader ) )
    {
      const Json::Value &r = c.items[0]->get( "rect_mm", Json::Value() );
      if ( r.isArray() && r.size() == 4 && r[0].isNumeric() && r[1].isNumeric() )
      {
        leader.x = r[0].asDouble();
        leader.y = r[1].asDouble();
        leader.w = r[2].isNumeric() ? r[2].asDouble() : 0.0;
        leader.h = r[3].isNumeric() ? r[3].asDouble() : 0.0;
      }
      else
      {
        return Apply::Blocked;
      }
    }
    Json::Value content = c.contentMm;
    if ( !content.isArray() || content.size() != 2 || !content[0].isNumeric() ||
         !content[1].isNumeric() )
    {
      content = c.items[0]->get( "content_mm", Json::Value() );
    }
    if ( ( !content.isArray() || content.size() != 2 || !content[0].isNumeric() ||
           !content[1].isNumeric() ) &&
         !c.textRef.empty() )
    {
      // Platform 9.0 text-driven sizing: derive the content box from the
      // referenced text item under the SAME deterministic width model the
      // preflight uses (no Qt, no font database — platform-independent).
      //   width  = the widest wrap line at the declared font;
      //   height = lines × size_pt × mm/pt × leading.
      // The wrap width is the item's declared rect width when positive,
      // else its max_size_mm width; with neither the text measures as a
      // single line. Unresolvable/empty text is a permanent failure, never
      // a silent zero-size box.
      const Json::Value *source = c.textItem;
      const std::string text =
        source != nullptr && source->isMember( "text" ) && ( *source )["text"].isString()
          ? ( *source )["text"].asString()
          : std::string();
      if ( text.empty() )
      {
        if ( failReason )
          *failReason = "fit_content text_ref '" + c.textRef +
                        "' does not resolve to an item with text";
        return Apply::Failed;
      }
      double sizePt = 9.0;
      double lineHeight = kDefaultLineHeightFactor;
      std::string breakPolicy = "none";
      if ( source->isMember( "font" ) && ( *source )["font"].isObject() )
      {
        const Json::Value &font = ( *source )["font"];
        if ( font.isMember( "size_pt" ) && font["size_pt"].isNumeric() )
          sizePt = font["size_pt"].asDouble();
        if ( font.isMember( "line_height" ) && font["line_height"].isNumeric() )
          lineHeight = font["line_height"].asDouble();
        if ( font.isMember( "break_policy" ) && font["break_policy"].isString() )
          breakPolicy = font["break_policy"].asString();
      }
      double wrapWidthMm = leader.w;
      if ( wrapWidthMm <= 0 )
      {
        const Json::Value &maxSize = c.items[0]->get( "max_size_mm", Json::Value() );
        if ( maxSize.isArray() && maxSize.size() == 2 && maxSize[0].isNumeric() )
          wrapWidthMm = maxSize[0].asDouble();
      }
      bool lineBudgetHit = false;
      const std::vector<std::string> lines =
        wrapWidthMm > 0
          ? wrapTextMmBudgeted( text, wrapWidthMm, sizePt, &lineBudgetHit, breakPolicy )
          : std::vector<std::string>{ text };
      double widthMm = 0.0;
      for ( const std::string &line : lines )
        widthMm = std::max( widthMm, measureLineMm( line, sizePt ) );
      const double heightMm =
        static_cast<double>( lines.size() ) * sizePt * kMmPerPoint * lineHeight;
      content = Json::Value( Json::arrayValue );
      content.append( widthMm );
      content.append( heightMm );
    }
    if ( !content.isArray() || content.size() != 2 || !content[0].isNumeric() ||
         !content[1].isNumeric() || !std::isfinite( content[0].asDouble() ) ||
         !std::isfinite( content[1].asDouble() ) )
    {
      if ( failReason )
        *failReason = "fit_content needs content_mm";
      return Apply::Failed;
    }
    Rect rect = leader;
    rect.w = content[0].asDouble();
    rect.h = content[1].asDouble();
    const Json::Value &minSize = c.items[0]->get( "min_size_mm", Json::Value() );
    const Json::Value &maxSize = c.items[0]->get( "max_size_mm", Json::Value() );
    if ( minSize.isArray() && minSize.size() == 2 &&
         minSize[0].isNumeric() && minSize[1].isNumeric() &&
         std::isfinite( minSize[0].asDouble() ) && std::isfinite( minSize[1].asDouble() ) )
    {
      rect.w = std::max( rect.w, minSize[0].asDouble() );
      rect.h = std::max( rect.h, minSize[1].asDouble() );
    }
    if ( maxSize.isArray() && maxSize.size() == 2 &&
         maxSize[0].isNumeric() && maxSize[1].isNumeric() &&
         std::isfinite( maxSize[0].asDouble() ) && std::isfinite( maxSize[1].asDouble() ) )
    {
      rect.w = std::min( rect.w, maxSize[0].asDouble() );
      rect.h = std::min( rect.h, maxSize[1].asDouble() );
    }
    rect.x = leader.x;
    rect.y = leader.y;
    if ( sameRect( leader, rect ) )
      return Apply::Satisfied;
    push( c.items[0], rect );
    return Apply::Applied;
  }

  if ( kind == "page_break" )
  {
    // Platform 9.0: move the single declared item to the next declared page.
    // Idempotent once applied; the target page's existence is validated
    // upstream and re-checked here so a hand-built document cannot silently
    // re-page content onto page 0.
    Json::Value *item = c.items[0];
    // Idempotent at the document level: the applied break is stamped on the
    // item, so re-solving a resolved document (compose → preflight →
    // compose round trips) does not re-break it onto yet another page.
    const Json::Value &stamp = item->get( "page_break_applied_by", Json::Value() );
    if ( stamp.isString() && stamp.asString() == c.cid )
      return Apply::Satisfied;
    const int currentPage =
      item->isMember( "page" ) && ( *item )["page"].isInt() ? ( *item )["page"].asInt() : 0;
    const int targetPage = currentPage + 1;
    if ( mPageHeights.find( targetPage ) == mPageHeights.end() )
    {
      if ( failReason )
        *failReason = "page_break target page " + std::to_string( targetPage ) +
                      " is not declared";
      return Apply::Failed;
    }
    // targetPage is currentPage+1 by construction, so an integral page field
    // can never equal it here — no additional equality short-circuit.
    targets.push_back( { item, Rect(), targetPage, c.cid } );
    return Apply::Applied;
  }

  if ( failReason )
    *failReason = "unsupported constraint kind '" + c.kind + "'";
  return Apply::Failed;
}

void Solver::applyTargets( const std::vector<TargetWrite> &targets )
{
  for ( const TargetWrite &write : targets )
  {
    if ( write.page >= 0 )
    {
      ( *write.item )["page"] = write.page;
      if ( !write.stamp.empty() )
        ( *write.item )["page_break_applied_by"] = write.stamp;
    }
    else
      writeRect( *write.item, write.target );
  }
}

bool Solver::holds( const ConstraintRuntime &c ) const
{
  std::vector<TargetWrite> targets;
  const Apply outcome = computeTargets( c, targets );
  return outcome == Apply::Satisfied; // no pending writes == currently holds
}

void Solver::decide( const ConstraintRuntime &c, const std::string &outcome,
                     const std::string &reason, bool recordAlways )
{
  if ( mSimulating )
    return;
  if ( outcome == "satisfied" && !recordAlways )
    return; // the ledger records decisions, not every no-op check
  if ( static_cast<int>( mDecisions.size() ) >= kMaxDecisions )
  {
    mDecisionsTruncated = true;
    return;
  }
  CompositionDecision decision;
  decision.cid = c.cid;
  decision.kind = c.kind;
  decision.outcome = outcome;
  decision.reason = reason;
  decision.order = static_cast<int>( mDecisions.size() );
  mDecisions.push_back( std::move( decision ) );
}

void Solver::enforceAnchorAuthority( ConstraintRuntime &c )
{
  if ( c.kind == "fit_content" || c.disabled )
    return;
  std::string anchoredFollower;
  for ( int k = 1; k < static_cast<int>( c.itemIds.size() ); ++k )
    if ( mAnchorIds.count( c.itemIds[k] ) )
    {
      anchoredFollower = c.itemIds[k];
      break;
    }
  if ( anchoredFollower.empty() )
    return;
  c.disabled = true;
  if ( mSimulating || c.anchorDecided )
    return;
  c.anchorDecided = true;
  const std::string reason = "conflicts with a declared anchor on '" + anchoredFollower +
                             "'; the anchor wins and the constraint is disabled";
  mReport.add( c.cid + "|anchor-conflict", c.cid + ": " + reason );
  decide( c, "anchor_wins", reason );
}

bool Solver::sweepHardOnce()
{
  bool wrote = resolveAnchors();
  wrote = clampSizes() || wrote;
  // Platform 9.0: per-pass trace (real passes only — simulations never
  // touch the trace). The entry records only passes where constraints
  // actually wrote; anchors/clamps move without a constraint identity and
  // are covered by the anchors_resolved/sizes_clamped counters.
  std::vector<std::string> appliedThisPass;
  int appliedTotal = 0;
  bool appliedTruncated = false;
  const bool traceThisPass = mTrace && !mSimulating;
  for ( auto &c : mConstraints )
  {
    if ( c.isSoft || c.disabled )
      continue;
    enforceAnchorAuthority( c );
    if ( c.disabled )
      continue;
    std::vector<TargetWrite> targets;
    std::string failReason;
    const Apply outcome = computeTargets( c, targets, &failReason );
    if ( outcome == Apply::Applied )
    {
      applyTargets( targets );
      wrote = true;
      if ( traceThisPass )
      {
        ++appliedTotal;
        if ( static_cast<int>( appliedThisPass.size() ) < kMaxTraceAppliedPerPass )
          appliedThisPass.push_back( c.cid );
        else
          appliedTruncated = true;
      }
      if ( !mSimulating && !c.decided )
      {
        c.decided = true;
        decide( c, "applied", "hard constraint applied during relaxation (pass " +
                                std::to_string( mPasses ) + ")" );
      }
    }
    else if ( outcome == Apply::Failed )
    {
      c.disabled = true; // reported once; leaves the sweep
      c.failReason = failReason;
      if ( !mSimulating )
      {
        mReport.add( c.cid + "|failed",
                     c.cid + ": " + ( failReason.empty()
                                        ? std::string( "cannot be applied; it leaves the sweep" )
                                        : failReason + " — it leaves the sweep" ) );
        // The ledger carries the refusal too (page_overflow evidence is a
        // first-class decision, not only a report note). Permanent failures
        // cannot participate in the unsat-core search: no subset removal of
        // OTHER constraints changes the geometry bound that caused them.
        // Recorded once, only in the real run: the unsat-core restore sweep
        // re-runs the final real pass and must not duplicate the refusal.
        if ( !c.failedDecided && !mSimulating )
        {
          c.failedDecided = true;
          decide( c, "failed",
                  failReason.empty() ? std::string( "constraint cannot be applied" )
                                     : failReason );
        }
      }
    }
    else if ( outcome == Apply::Blocked )
    {
      c.blockedInLastPass = true; // inputs may materialize in a later pass
    }
  }
  // Flush the trace entry only for passes with constraint writes: a
  // converged final pass records nothing.
  if ( traceThisPass && !appliedThisPass.empty() )
  {
    CompositionTraceEntry entry;
    entry.pass = mPasses > 0 ? mPasses : 0;
    entry.moves = appliedTotal;
    entry.applied = std::move( appliedThisPass );
    entry.truncated = appliedTruncated;
    mTrace->push_back( std::move( entry ) );
  }
  return wrote;
}

void Solver::relaxHard()
{
  std::vector<CompositionTraceEntry> trace;
  mTrace = &trace;
  // Platform 9.0 oscillation attribution: constraints that wrote in the
  // FINAL pass are the fighters behind the non-convergence (a pass with no
  // writes converges; a pass with writes at exhaustion means geometry was
  // still flipping).
  std::vector<CompositionOscillation> oscillations;
  for ( mPasses = 1; mPasses <= kMaxRelaxationPasses; ++mPasses )
  {
    for ( auto &c : mConstraints )
      c.blockedInLastPass = false;
    const bool wrote = sweepHardOnce();
    if ( !wrote )
    {
      // Fixpoint: every satisfiable constraint holds, nothing moved this
      // pass — the layout is stable.
      mConverged = true;
      mTrace = nullptr;
      mPassesTrace = std::move( trace );
      return;
    }
  }
  mPasses = kMaxRelaxationPasses;
  mConverged = false;
  mPassesTrace = std::move( trace );
  mTrace = nullptr;
  // Fighters: applied in the final (exhausted) pass, in trace order.
  if ( !mPassesTrace.empty() )
  {
    const CompositionTraceEntry &last = mPassesTrace.back();
    for ( const auto &cid : last.applied )
    {
      for ( const auto &c : mConstraints )
        if ( c.cid == cid )
        {
          CompositionOscillation oscillation;
          oscillation.cid = c.cid;
          oscillation.kind = c.kind;
          oscillations.push_back( oscillation );
          break;
        }
    }
  }
  restoreRects( mPreSolveRects );
  std::string ids;
  for ( const auto &c : mConstraints )
    if ( !c.isSoft && !c.disabled )
      ids += ( ids.empty() ? "" : ", " ) + c.cid;
  if ( !oscillations.empty() )
  {
    std::string fighters;
    for ( const auto &oscillation : oscillations )
      fighters += ( fighters.empty() ? "" : ", " ) + oscillation.cid;
    mReport.add( "|oscillation",
                 "oscillation detected: " + fighters +
                   " were still writing when the pass budget was exhausted — a "
                   "contradictory cycle, not progress; the layout was rolled back "
                   "to its pre-solve geometry" );
    mOscillations = std::move( oscillations );
  }
  mReport.add( "|non-convergence",
               "constraint relaxation did not converge within " +
                 std::to_string( kMaxRelaxationPasses ) + " passes; still active: " +
                 ( ids.empty() ? std::string( "(none)" ) : ids ) );
}

void Solver::snapshotGeometry()
{
  mPreSolveRects.clear();
  saveRects( mPreSolveRects );
}

void Solver::saveRects( std::vector<RectSnapshot> &out ) const
{
  out.clear();
  // Iterate the collections directly (not mById): anchors and size clamps
  // also touch id-less items, and the restore must cover every rect the
  // solver could have modified.
  std::vector<std::string> allCollections;
  for ( int c = 0; c < mapspec::kCollectionCount; ++c )
    allCollections.push_back( mapspec::kCollections[c] );
  allCollections.push_back( "items" );
  for ( const auto &collection : allCollections )
  {
    if ( !mSpec.isMember( collection ) || !mSpec[collection].isArray() )
      continue;
    for ( Json::Value::ArrayIndex i = 0; i < mSpec[collection].size(); ++i )
    {
      Json::Value &item = mSpec[collection][i];
      if ( !item.isObject() )
        continue;
      RectSnapshot snapshot;
      snapshot.item = &item;
      snapshot.rect = item.isMember( "rect_mm" ) ? item.get( "rect_mm", Json::Value() )
                                                 : Json::Value();
      snapshot.page = item.isMember( "page" ) ? item.get( "page", Json::Value() )
                                              : Json::Value();
      snapshot.pageBreakStamp =
        item.isMember( "page_break_applied_by" )
          ? item.get( "page_break_applied_by", Json::Value() )
          : Json::Value();
      out.push_back( std::move( snapshot ) );
    }
  }
}

void Solver::restoreRects( const std::vector<RectSnapshot> &snapshots ) const
{
  for ( const RectSnapshot &snapshot : snapshots )
  {
    if ( snapshot.rect.isNull() )
      snapshot.item->removeMember( "rect_mm" );
    else
      ( *snapshot.item )["rect_mm"] = snapshot.rect;
    // The page_break writes live outside rect_mm; the rollback restores them
    // with the same null-means-absent contract.
    if ( snapshot.page.isNull() )
      snapshot.item->removeMember( "page" );
    else
      ( *snapshot.item )["page"] = snapshot.page;
    if ( snapshot.pageBreakStamp.isNull() )
      snapshot.item->removeMember( "page_break_applied_by" );
    else
      ( *snapshot.item )["page_break_applied_by"] = snapshot.pageBreakStamp;
  }
}

void Solver::searchCores()
{
  // For every active hard constraint that does NOT hold at the hard fixpoint,
  // run the bounded unsat-core search: find the smallest subset (within the
  // declared radius) of conflicting constraints whose absence would let this
  // constraint be satisfied. The search re-runs the bounded hard sweep on the
  // pre-solve geometry with the subset disabled — a bounded, honest witness,
  // never claimed to be a global minimum.
  //
  // R16-D T08 WP-11: the simulation budget is SLICED per target so a wide,
  // legitimately-unresolvable neighborhood cannot starve later targets to
  // zero evidence ("budget was exhausted" on a core one simulation away).
  // The global cap still bounds the whole searchCores pass.
  int pendingTargets = 0;
  for ( const auto &counted : mConstraints )
    if ( !counted.isSoft && !counted.disabled && !holds( counted ) )
      ++pendingTargets;
  const int perTargetBudget =
    std::max( 1, kMaxCoreSimulations / std::max( 1, pendingTargets ) );
  for ( const auto &target : mConstraints )
  {
    if ( target.isSoft || target.disabled || mSimulating )
      continue;
    if ( holds( target ) )
      continue;
    // Candidate neighborhood: hard constraints sharing ≥1 item with the
    // target, canonical order, capped at kMaxCoreCandidates. The anchor of a
    // shared item participates as a pseudo-member (anchors are the stronger
    // contract — disabling their constraint opponents is the meaningful
    // counterfactual).
    std::vector<ConstraintRuntime *> candidates;
    for ( auto &other : mConstraints )
    {
      if ( other.isSoft || other.disabled || other.index == target.index )
        continue; // runtime identity: duplicate declared ids stay distinct
      bool shares = false;
      for ( const std::string &id : other.itemIds )
        shares = shares || std::count( target.itemIds.begin(), target.itemIds.end(), id ) > 0;
      if ( !shares )
        continue;
      if ( static_cast<int>( candidates.size() ) < kMaxCoreCandidates )
        candidates.push_back( &other );
    }

    Json::Value coreEntry( Json::objectValue );
    coreEntry["constraint"] = target.cid;
    bool found = false;
    bool bounded = false;
    bool searched = false;
    std::vector<int> chosen;
    const int n = static_cast<int>( candidates.size() );
    const int maxSubset = std::min( kMaxCoreSubsetSize, n );
    // Per-target slice: at least one witness attempt while any global
    // budget remains (a target one simulation from its core must not be
    // starved by an earlier neighborhood), capped by the global budget.
    int targetBudget = std::min( perTargetBudget, kMaxCoreSimulations - mSimulations );
    if ( targetBudget < 1 && mSimulations < kMaxCoreSimulations )
      targetBudget = 1;
    int targetSpent = 0;
    for ( int size = 1; size <= maxSubset && !found; ++size )
    {
      std::vector<int> combination( size );
      for ( int i = 0; i < size; ++i )
        combination[i] = i;
      while ( !found )
      {
        ++mSimulations;
        ++targetSpent;
        if ( mSimulations > kMaxCoreSimulations || targetSpent > targetBudget )
        {
          bounded = true;
          break;
        }
        searched = true;
        // Simulation: pre-solve geometry + all candidates re-enabled except
        // the tested subset, reports suppressed.
        restoreRects( mPreSolveRects );
        for ( auto &c : mConstraints )
          c.disabled = false;
        for ( int idx : combination )
          candidates[idx]->disabled = true;
        mSimulating = true;
        for ( int pass = 0; pass < kMaxRelaxationPasses; ++pass )
        {
          if ( !sweepHardOnce() )
            break;
        }
        mSimulating = false;
        found = holds( target );
        if ( found )
          chosen = combination;
        // Next combination (lexicographic index order).
        int pos = size - 1;
        while ( pos >= 0 && combination[pos] == n - size + pos )
          --pos;
        if ( pos < 0 )
          break;
        ++combination[pos];
        for ( int i = pos + 1; i < size; ++i )
          combination[i] = combination[i - 1] + 1;
      }
      if ( bounded )
        break;
    }
    // Restore the real post-fixpoint state. blockedInLastPass must be
    // cleared first: the re-sweep mirrors the FINAL real pass (which itself
    // started by clearing the flags), and stale flags from mid-re-run
    // passes would make finalize() report phantom "blocked" violations.
    restoreRects( mPreSolveRects );
    for ( auto &c : mConstraints )
    {
      c.disabled = false;
      c.blockedInLastPass = false;
    }
    // Mirror relaxHard exactly — including the #864 rollback: a system that
    // exhausted the budget in the real run must ALSO exhaust (and roll
    // back) here, otherwise the restore sweep would park the document in
    // mid-oscillation geometry instead of the reported pre-solve snapshot.
    int restorePass = 0;
    for ( ; restorePass < kMaxRelaxationPasses; ++restorePass )
    {
      for ( auto &c : mConstraints )
        c.blockedInLastPass = false;
      if ( !sweepHardOnce() )
        break;
    }
    if ( restorePass == kMaxRelaxationPasses )
      restoreRects( mPreSolveRects );
    // Re-apply anchor authority + failed leave-sweep state for disabled
    // constraints so finalize() counts them exactly as the real run did.
    for ( auto &c : mConstraints )
    {
      if ( c.isSoft || c.disabled )
        continue;
      enforceAnchorAuthority( c );
    }

    coreEntry["core"] = Json::Value( Json::arrayValue );
    coreEntry["core"].append( target.cid );
    if ( found )
    {
      for ( int idx : chosen )
        coreEntry["core"].append( candidates[idx]->cid );
      coreEntry["explanation"] = "'" + target.cid + "' is satisfiable only without " +
                                 std::to_string( static_cast<int>( chosen.size() ) ) +
                                 " of its conflicting constraints (bounded search)";
      mReport.add( target.cid + "|unsat-core",
                   target.cid + ": unsatisfied — minimal conflicting subset found: " +
                     coreEntry["explanation"].asString() );
    }
    else
    {
      if ( bounded )
        coreEntry["bounded"] = true; // truncation actually happened
      coreEntry["explanation"] =
        bounded
          ? "the search budget was exhausted before a conflicting subset was "
            "found (candidates: " + std::to_string( n ) + ", simulations: " +
            std::to_string( mSimulations ) + "); the core may exist beyond the radius"
          : "no conflicting subset within the search radius explains the "
            "failure (candidates: " + std::to_string( n ) + ", exhaustive over the " +
            std::to_string( searched ? mSimulations : 0 ) + " simulations performed)";
      mReport.add( target.cid + "|unsat-core",
                   target.cid + ": unsatisfied — " + coreEntry["explanation"].asString() );
    }
    mUnsatCores.append( coreEntry );
  }
}

void Solver::applySofts()
{
  // A non-converged hard phase has already rolled the document back to its
  // pre-solve geometry (#864). Soft writes on top of that snapshot would
  // silently invalidate the rollback while the report still claims it.
  if ( !mConverged )
    return;
  // SOFT phase: canonical-order greedy application. A soft application that
  // would break any hard constraint or any higher-ranked (earlier) soft
  // constraint is REVERTED and reported — rank, not luck, decides which
  // constraint keeps the scarce space.
  for ( mSoftPasses = 1; mSoftPasses <= kMaxSoftPasses; ++mSoftPasses )
  {
    bool anyWritten = false;
    for ( auto &c : mConstraints )
    {
      if ( !c.isSoft || c.disabled )
        continue;
      enforceAnchorAuthority( c );
      if ( c.disabled )
        continue;
      std::vector<TargetWrite> targets;
      std::string failReason;
      const Apply outcome = computeTargets( c, targets, &failReason );
      if ( outcome == Apply::Satisfied )
      {
        c.blockedInLastPass = false;
        continue;
      }
      if ( outcome == Apply::Failed )
      {
        c.disabled = true;
        c.failReason = failReason;
        mReport.add( c.cid + "|failed",
                     c.cid + ": " + ( failReason.empty()
                                        ? std::string( "cannot be applied; it leaves the sweep" )
                                        : failReason + " — it leaves the sweep" ) );
        // Same ledger contract as the hard sweep: the refusal itself is the
        // decision record — once (P2-1).
        if ( !c.failedDecided )
        {
          c.failedDecided = true;
          decide( c, "failed",
                  failReason.empty() ? std::string( "constraint cannot be applied" )
                                     : failReason );
        }
        continue;
      }
      if ( outcome == Apply::Blocked )
      {
        c.blockedInLastPass = true; // inputs may materialize in a later pass
        continue;
      }
      // Rank-aware conflict check: snapshot this constraint's writes, apply,
      // verify all hard + higher-ranked soft constraints still hold.
      std::vector<RectSnapshot> before;
      saveRects( before );
      applyTargets( targets );
      std::string conflict;
      for ( const auto &other : mConstraints )
      {
        if ( other.index == c.index || other.disabled )
          continue; // runtime identity: duplicate declared ids stay distinct
        // Hard constraints always outrank softs; softs outrank later softs
        // by canonical order position (NOT declaration index).
        const bool higherRanked = !other.isSoft || other.rank < c.rank;
        if ( !higherRanked )
          continue;
        // R1-agent-P2-04 (#1931): a constraint whose inputs are missing
        // (Blocked) is never Satisfied, so treating its false verdict as a
        // conflict rejected EVERY soft write and blamed the unrelated hard
        // constraint. Such a constraint cannot be broken by this write either
        // (it writes nothing), so it must not veto one.
        std::vector<TargetWrite> otherTargets;
        const Apply otherOutcome = computeTargets( other, otherTargets );
        if ( otherOutcome == Apply::Blocked )
          continue;
        if ( otherOutcome != Apply::Satisfied )
        {
          conflict = other.cid;
          break;
        }
      }
      if ( !conflict.empty() )
      {
        restoreRects( before );
        c.rejected = true;
        const std::string reason =
          "rejected: applying it would break '" + conflict +
          "' (higher-ranked constraint keeps the geometry)";
        mReport.add( c.cid + "|rejected", c.cid + ": " + reason );
        if ( !c.rejectedDecided )
        {
          c.rejectedDecided = true;
          decide( c, "rejected", reason );
        }
        continue;
      }
      anyWritten = true;
      // Match the hard-phase ledger contract: the first successful write is
      // the decision. Multi-pass materialization (notably fit_content whose
      // min-size clamp changes the wrap width) may write again, but duplicate
      // entries only consume the bounded ledger without adding evidence.
      if ( !c.decided )
      {
        c.decided = true;
        decide( c, "applied",
                "applied in canonical order (priority " + std::to_string( c.priority ) + ", weight " +
                  std::to_string( c.weight ) + ")" );
      }
    }
    if ( !anyWritten )
      return; // fixpoint: no soft constraint can move further
  }
  mSoftsExhaustedBudget = true;
  mReport.add( "|soft-non-convergence",
               "soft constraint application did not settle within " +
                 std::to_string( kMaxSoftPasses ) + " passes; remaining soft constraints are "
                 "reported as unsatisfied" );
}

void Solver::finalize( CompositionResult &result )
{
  int hardTotal = mArityFailuresHard;
  int hardSolved = 0;
  int softCount = 0;
  int softSatisfied = 0;
  double satisfiedWeight = 0.0;
  double violatedWeight = 0.0;
  for ( const auto &c : mConstraints )
  {
    if ( c.isSoft )
    {
      ++softCount;
      const bool holdsNow = !c.disabled && holds( c ) &&
                            !( mSoftsExhaustedBudget && c.blockedInLastPass );
      if ( holdsNow )
      {
        ++softSatisfied;
        satisfiedWeight += c.weight;
      }
      else
      {
        violatedWeight += c.weight;
        CompositionViolation violation;
        violation.cid = c.cid;
        violation.kind = c.kind;
        if ( c.disabled )
          violation.reason = c.failReason.empty()
                               ? "disabled (anchor conflict or permanent failure)"
                               : c.failReason;
        else if ( c.rejected )
          violation.reason = "rejected: a higher-ranked constraint keeps the geometry";
        else
        {
          violation.reason = "not satisfied at the final geometry";
          // Blocked softs produce no other report line — surface them so
          // preflight sees every violated soft, not only the loud ones.
          mReport.add( c.cid + "|soft-unsat",
                       c.cid + ": soft constraint not satisfied at the final geometry "
                               "(inputs never materialized)" );
        }
        result.violated.push_back( violation );
      }
      continue;
    }
    ++hardTotal;
    // Only constraints that are active AND settled count as solved: a
    // hard-failed (disabled) constraint never solved, a constraint still
    // blocked at the fixpoint never applied, and a non-converged layout
    // cannot claim any solver constraint as satisfied.
    const bool solved = mConverged && !c.disabled && !c.blockedInLastPass;
    if ( solved )
    {
      ++hardSolved;
      continue;
    }
    CompositionViolation violation;
    violation.cid = c.cid;
    violation.kind = c.kind;
    if ( c.disabled )
      violation.reason = c.failReason.empty()
                           ? "disabled (anchor conflict or permanent failure)"
                           : c.failReason;
    else if ( !mConverged )
      // On non-convergence only the constraints that verifiably do NOT hold
      // at the final geometry are listed as violated — holding constraints
      // stay out of the violation list even though none may claim "solved".
      violation.reason = holds( c ) ? "unresolved: the relaxation did not converge"
                                    : "not satisfied at the fixpoint";
    else
      violation.reason = "blocked at the fixpoint (inputs never materialized)";
    result.violated.push_back( violation );
  }
  result.constraintsTotal = hardTotal;
  result.constraintsSolved = mConverged ? hardSolved : 0;
  result.softTotal = softCount;
  result.softSatisfied = softSatisfied;
  result.satisfiedWeight = satisfiedWeight;
  result.violatedWeight = violatedWeight;
  result.passes = mPasses;
  result.converged = mConverged;
  result.anchorsResolved = static_cast<int>( mAnchorIds.size() );
  result.sizesClamped = static_cast<int>( mClampedIds.size() );
  result.decisions = std::move( mDecisions );
  if ( mDecisionsTruncated )
  {
    CompositionDecision truncated;
    truncated.cid = "(ledger)";
    truncated.kind = "(ledger)";
    truncated.outcome = "truncated";
    truncated.reason = "decisions ledger truncated at kMaxDecisions";
    result.decisions.push_back( std::move( truncated ) );
  }
  result.unsatCores = mUnsatCores;
  result.fixpointPolicy = "canonical: hard before soft, priority desc, weight desc, index asc";
  // Platform 9.0 evidence surfaces.
  result.oscillations = mOscillations;
  result.trace = mPassesTrace;
  // Copied last so every report line added while accounting (e.g. blocked
  // softs) is included, in report order.
  for ( const auto &note : mReport.notes() )
    result.unsatisfied.push_back( note );
}

} // namespace

Json::Value CompositionResult::toJson() const
{
  Json::Value out( Json::objectValue );
  out["anchors_resolved"] = anchorsResolved;
  out["sizes_clamped"] = sizesClamped;
  out["constraints_solved"] = constraintsSolved;
  out["constraints_total"] = constraintsTotal;
  out["passes"] = passes;
  out["converged"] = converged;
  Json::Value array( Json::arrayValue );
  for ( const auto &note : unsatisfied )
    array.append( note );
  out["unsatisfied"] = array;
  // Platform 7.0 explainability surface (additive).
  out["soft_total"] = softTotal;
  out["soft_satisfied"] = softSatisfied;
  out["satisfied_weight"] = satisfiedWeight;
  out["violated_weight"] = violatedWeight;
  out["fixpoint_policy"] = fixpointPolicy;
  Json::Value decisionsJson( Json::arrayValue );
  for ( const auto &decision : decisions )
  {
    Json::Value entry( Json::objectValue );
    entry["cid"] = decision.cid;
    entry["kind"] = decision.kind;
    entry["outcome"] = decision.outcome;
    entry["reason"] = decision.reason;
    entry["order"] = decision.order;
    decisionsJson.append( entry );
  }
  out["decisions"] = decisionsJson;
  Json::Value violatedJson( Json::arrayValue );
  for ( const auto &violation : violated )
  {
    Json::Value entry( Json::objectValue );
    entry["cid"] = violation.cid;
    entry["kind"] = violation.kind;
    entry["reason"] = violation.reason;
    violatedJson.append( entry );
  }
  out["violated"] = violatedJson;
  out["unsat_cores"] = unsatCores;
  // Platform 9.0 evidence surfaces (additive).
  Json::Value oscillationsJson( Json::arrayValue );
  for ( const auto &oscillation : oscillations )
  {
    Json::Value entry( Json::objectValue );
    entry["cid"] = oscillation.cid;
    entry["kind"] = oscillation.kind;
    oscillationsJson.append( entry );
  }
  out["oscillations"] = oscillationsJson;
  Json::Value traceJson( Json::arrayValue );
  for ( const auto &entry : trace )
  {
    Json::Value passJson( Json::objectValue );
    passJson["pass"] = entry.pass;
    passJson["moves"] = entry.moves;
    Json::Value appliedJson( Json::arrayValue );
    for ( const auto &cid : entry.applied )
      appliedJson.append( cid );
    passJson["applied"] = appliedJson;
    if ( entry.truncated )
      passJson["truncated"] = true;
    traceJson.append( passJson );
  }
  out["trace"] = traceJson;
  return out;
}

CompositionResult resolveComposition( Json::Value &spec, double marginDefaultMm )
{
  CompositionResult result;
  if ( !spec.isObject() || !spec.isMember( "page" ) || !spec["page"].isObject() )
    return result;
  // R1-agent-P2-02 (#1931): jsoncpp's asDouble() throws Json::RuntimeError on
  // a non-numeric member, and resolveCompositionPass runs before
  // validateMapSpec in compose/preflight/repair — {"width_mm": "297"} used to
  // escape the tool boundary as an exception. Guard the type and the value.
  const Json::Value &pageWidth = spec["page"].get( "width_mm", Json::Value( 297.0 ) );
  const Json::Value &pageHeight = spec["page"].get( "height_mm", Json::Value( 210.0 ) );
  if ( !pageWidth.isNumeric() || !pageHeight.isNumeric() ||
       !std::isfinite( pageWidth.asDouble() ) || !std::isfinite( pageHeight.asDouble() ) )
  {
    result.unsatisfied.push_back( "page width_mm/height_mm must be finite numbers" );
    return result;
  }
  const double pageW = pageWidth.asDouble();
  const double pageH = pageHeight.asDouble();
  if ( !( pageW > 0 ) || !( pageH > 0 ) )
  {
    result.unsatisfied.push_back( "page geometry must be positive before composition resolves" );
    return result;
  }

  Report report;
  Solver solver( spec, marginDefaultMm, report );
  solver.normalize();
  solver.buildRuntimes();
  solver.sortCanonical();
  solver.detectCycles();
  solver.snapshotGeometry();
  solver.relaxHard();
  solver.searchCores();
  solver.applySofts();
  solver.finalize( result );
  return result;
}

CompositionResult resolveCompositionScoped( Json::Value &spec, double marginDefaultMm,
                                            const std::vector<std::string> &focusItemIds )
{
  CompositionResult result;
  if ( !spec.isObject() || !spec.isMember( "page" ) || !spec["page"].isObject() )
    return result;
  // Same guard as resolveComposition (R1-agent-P2-02, #1931): a non-numeric
  // page dimension must be a reported unsatisfied constraint, not a throw.
  const Json::Value &pageWidth = spec["page"].get( "width_mm", Json::Value( 297.0 ) );
  const Json::Value &pageHeight = spec["page"].get( "height_mm", Json::Value( 210.0 ) );
  if ( !pageWidth.isNumeric() || !pageHeight.isNumeric() ||
       !std::isfinite( pageWidth.asDouble() ) || !std::isfinite( pageHeight.asDouble() ) )
  {
    result.unsatisfied.push_back( "page width_mm/height_mm must be finite numbers" );
    return result;
  }
  const double pageW = pageWidth.asDouble();
  const double pageH = pageHeight.asDouble();
  if ( !( pageW > 0 ) || !( pageH > 0 ) )
  {
    result.unsatisfied.push_back( "page geometry must be positive before composition resolves" );
    return result;
  }

  Report report;
  Solver solver( spec, marginDefaultMm, report );
  solver.setFocusIds( focusItemIds );
  solver.normalize();
  solver.buildRuntimes();
  solver.sortCanonical();
  solver.detectCycles();
  solver.snapshotGeometry();
  solver.relaxHard();
  solver.searchCores();
  solver.applySofts();
  solver.finalize( result );
  return result;
}

Json::Value resolveCompositionPass( Json::Value &spec )
{
  std::vector<std::string> conditionErrors;
  if ( spec.isObject() && spec.isMember( "condition_context" ) )
  {
    sicnu::agent::mapspec::resolveMapSpecConditions( spec, spec["condition_context"],
                                                     &conditionErrors );
  }
  const double marginDefault = tokenNumber( resolveTokenSet( spec ), "spacing.margin_mm", 12.0 );
  Json::Value out = resolveComposition( spec, marginDefault ).toJson();
  if ( !conditionErrors.empty() )
  {
    Json::Value errors( Json::arrayValue );
    for ( const std::string &error : conditionErrors )
      errors.append( error );
    out["condition_errors"] = errors;
  }
  return out;
}

Json::Value composeProvenance( const Json::Value &spec )
{
  Json::Value provenance( Json::objectValue );
  if ( spec.isMember( "template" ) && spec["template"].isString() )
    provenance["template"] = spec["template"];
  // Platform 9.0: structured template lineage (id + version + parents)
  // stamped by instantiateTemplate rides along when present.
  if ( spec.isMember( "template_provenance" ) && spec["template_provenance"].isObject() )
    provenance["template_provenance"] = spec["template_provenance"];
  Json::Value components( Json::arrayValue );
  for ( int c = 0; c < sicnu::agent::mapspec::kCollectionCount; ++c )
  {
    const char *collection = sicnu::agent::mapspec::kCollections[c];
    if ( !spec.isMember( collection ) || !spec[collection].isArray() )
      continue;
    for ( const auto &item : spec[collection] )
    {
      if ( !item.isObject() || !item.isMember( "source_component" ) )
        continue;
      const Json::Value &ref = item["source_component"];
      const std::string componentId =
        ref.isString() ? ref.asString()
                       : ref.isObject() && ref.isMember( "id" ) && ref["id"].isString()
                             ? ref["id"].asString()
                             : std::string();
      if ( componentId.empty() )
        continue;
      Json::Value entry( Json::objectValue );
      entry["id"] = componentId;
      if ( ref.isObject() && ref.isMember( "variant" ) && ref["variant"].isString() )
        entry["variant"] = ref["variant"];
      components.append( entry );
    }
  }
  provenance["components"] = components;
  // Production 11.0: data-driven provenance — every item that declares a
  // `binding` (charts, dynamic labels, tables) contributes the binding's
  // identifying members so the delivered map can name its data context.
  // Bounded: at most 64 entries, members mode/layer/field/expression only.
  Json::Value bindings( Json::arrayValue );
  for ( int c = 0; c < sicnu::agent::mapspec::kCollectionCount && bindings.size() < 64; ++c )
  {
    const char *collection = sicnu::agent::mapspec::kCollections[c];
    if ( !spec.isMember( collection ) || !spec[collection].isArray() )
      continue;
    for ( const auto &item : spec[collection] )
    {
      if ( bindings.size() >= 64 )
        break;
      if ( !item.isObject() || !item.isMember( "id" ) || !item["id"].isString() ||
           !item.isMember( "binding" ) || !item["binding"].isObject() )
        continue;
      const Json::Value &binding = item["binding"];
      Json::Value entry( Json::objectValue );
      entry["id"] = item["id"];
      entry["collection"] = collection;
      for ( const char *member : { "mode", "layer", "field", "expression" } )
        if ( binding.isMember( member ) && binding[member].isString() )
          entry[member] = binding[member];
      bindings.append( entry );
    }
  }
  provenance["bindings"] = bindings;
  return provenance;
}

} // namespace sicnu::agent::cartography
