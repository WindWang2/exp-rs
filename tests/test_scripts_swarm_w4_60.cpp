/***************************************************************************
  tests/test_scripts_swarm_w4_60.cpp — Cluster W4-60 regression case.

  Pins that the merge-integrity gate's branch-aware scanner attributes
  registrations inside nested-paren one-line ifs to the correct depth: a
  name inside the if and outside it must trigger the scope-vs-own-if
  coexistence count (2), while distinct names count once each.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QProcess>
#include <QString>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "merge registration integrity: nested-paren one-line ifs keep correct depth attribution [R1-scripts-P3-14]",
           "[scripts][w4_60][mergegate]" )
{
  const QString probe = QString::fromUtf8( R"py(import sys
sys.path.insert(0, 'scripts')
import check_merge_registration_integrity as m
# Same name inside a nested-paren one-line if and outside it: the two coexist
# whenever the condition holds, so the duplicate maximum must be 2 — only
# possible when the inner registration is attributed to the INNER depth.
text = 'if((NOT WIN32) AND (X OR Y)) add_test(NAME dup COMMAND c) endif() add_test(NAME dup COMMAND c)\n'
counts = m._branch_aware_counts(text, m.ADD_TEST_RE)
if counts.get('dup') != 2:
    raise SystemExit('coexistence not detected under nested parens: %r' % counts)
# Distinct names must count once each — no phantom duplicate, no loss.
text2 = 'if((NOT WIN32) AND (X OR Y)) add_test(NAME inner COMMAND c) endif()\nadd_test(NAME outer COMMAND c)\n'
counts2 = m._branch_aware_counts(text2, m.ADD_TEST_RE)
if counts2 != {'inner': 1, 'outer': 1}:
    raise SystemExit('unexpected counts: %r' % counts2)
# Deeper nesting keeps the same attribution.
text3 = 'if(((A) OR (B AND (C OR D)))) add_test(NAME deep COMMAND c) endif() add_test(NAME deep COMMAND c)\n'
if m._branch_aware_counts(text3, m.ADD_TEST_RE).get('deep') != 2:
    raise SystemExit('deep nesting misattributed')
print('nested-paren-depth-ok')
)py" );

  QProcess process;
  process.setWorkingDirectory( QStringLiteral( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ), { QStringLiteral( "-c" ), probe } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const std::string stderrText = process.readAllStandardError().toStdString();

  INFO( "stderr: " << stderrText );
  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( QString::fromUtf8( process.readAllStandardOutput() ).contains( QStringLiteral( "nested-paren-depth-ok" ) ) );
}
