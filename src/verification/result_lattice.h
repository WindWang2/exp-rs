/***************************************************************************
  result_lattice.h — the ONE three-valued verdict algebra (#2319)

  Every verdict roll-up in the repository answers the same three questions,
  and this header is the single place the answers live:

    empty evidence     -> Indeterminate  (vacuous truth is not success)
    any failure        -> Fail           (failure dominates)
    unknown/incomplete -> Indeterminate  (never silently dropped)

  A verification layer whose failure mode is silence is worse than none:
  "continue with what we have" reads as success downstream, so partial
  evidence must surface as Indeterminate — never as a quiet PASS.

  Modules keep their own wire spellings and their own enum names (several
  are persisted formats that cannot move). What converges here is the
  ALGEBRA, not the nouns: each module maps its verdicts into the lattice,
  combines, and maps back. The lattice itself never carries module-level
  wire strings.
 ***************************************************************************/
#pragma once

#include <initializer_list>

namespace sicnu::verification
{

enum class LatticeVerdict
{
  Pass,
  Fail,
  Indeterminate,
};

/// Combines a range of lattice verdicts by the shared algebra:
/// empty range -> Indeterminate; any Fail -> Fail; otherwise any
/// Indeterminate -> Indeterminate; else Pass.
template <typename Iter>
constexpr LatticeVerdict latticeCombine( Iter first, Iter last )
{
  if ( first == last )
    return LatticeVerdict::Indeterminate;
  bool anyIndeterminate = false;
  for ( Iter it = first; it != last; ++it )
  {
    if ( *it == LatticeVerdict::Fail )
      return LatticeVerdict::Fail;
    if ( *it == LatticeVerdict::Indeterminate )
      anyIndeterminate = true;
  }
  return anyIndeterminate ? LatticeVerdict::Indeterminate : LatticeVerdict::Pass;
}

constexpr LatticeVerdict latticeCombine( std::initializer_list<LatticeVerdict> verdicts )
{
  return latticeCombine( verdicts.begin(), verdicts.end() );
}

/// One-check mapping helper: a failed ERROR-severity check is a Fail; a
/// failed non-error check or an absent/unknown answer is Indeterminate —
/// the partial-evidence rule the lattice exists to protect.
constexpr LatticeVerdict latticeFromCheck( const bool passed, const bool errorSeverity )
{
  if ( passed )
    return LatticeVerdict::Pass;
  return errorSeverity ? LatticeVerdict::Fail : LatticeVerdict::Indeterminate;
}

} // namespace sicnu::verification
