/***************************************************************************
 sicnu_test_portability.h — the single cross-platform seam for test code
 that needs the current process id or the process environment
 (GOAL 05 WP A, issues #2809–#2814).

 Test targets must include this header instead of <unistd.h> and instead of
 calling ::getpid / ::setenv / ::unsetenv directly: MSVC's UCRT provides
 none of those, so an unguarded call breaks the canonical Windows build
 even when the POSIX behavior itself is irrelevant to the assertion.

 Header-only, quoted includes resolve relative to tests/ (same discipline
 as support/exprs_test_env.h) — consumers need no extra CMake wiring.
 Qt-free on purpose so QtCore-only and pure Catch2 targets can use it.
***************************************************************************/
#pragma once

#include <cstdlib> // ::getenv (ScopedEnv snapshot)
#include <string>

#ifndef _WIN32
#include <unistd.h> // getpid, setenv, unsetenv
#else
#include <process.h> // _getpid
#include <stdlib.h>  // _putenv_s
#endif

namespace sicnu_test
{

/// Current process id (POSIX getpid / Windows _getpid). Used for
/// process-unique scratch names so parallel ctest workers cannot trample
/// each other's fixtures.
inline long pid()
{
#ifdef _WIN32
    return static_cast<long>( ::_getpid() );
#else
    return static_cast<long>( ::getpid() );
#endif
}

/// setenv(3) equivalent with overwrite always enabled — every migrated call
/// site passes overwrite=1, so the seam does not carry the parameter.
/// Returns true when the variable holds @p value afterwards.
inline bool setEnv( const std::string &name, const std::string &value )
{
#ifdef _WIN32
    return ::_putenv_s( name.c_str(), value.c_str() ) == 0;
#else
    return ::setenv( name.c_str(), value.c_str(), 1 ) == 0;
#endif
}

/// unsetenv(3) equivalent. Returns true when the variable is gone.
/// MSVC notes (review #2 P0): _putenv_s(name, nullptr) trips the UCRT
/// invalid-parameter handler (process termination + mini-dump) — the
/// documented deletion form is the EMPTY string. Consequently on Windows
/// setEnv(name, "") also deletes: test code that needs a distinct empty
/// value must gate on the reader's semantics (every src-side flag reader
/// treats empty and absent alike).
inline bool unsetEnv( const std::string &name )
{
#ifdef _WIN32
    return ::_putenv_s( name.c_str(), "" ) == 0;
#else
    return ::unsetenv( name.c_str() ) == 0;
#endif
}

/// RAII environment mutation for one test scope: construction sets
/// @p name to @p value, destruction restores whatever held before
/// (presence with the old value, or absence if it was not set). Without
/// the restore, a case that leaks a variable changes the behavior of every
/// later case in the same binary (process-global state).
class ScopedEnv
{
  public:
    ScopedEnv( const std::string &name, const std::string &value )
        : m_name( name )
        , m_hadValue( ::getenv( name.c_str() ) != nullptr )
        , m_oldValue( m_hadValue ? ::getenv( name.c_str() ) : "" )
    {
        setEnv( name, value );
    }
    ~ScopedEnv()
    {
        if ( m_hadValue )
            setEnv( m_name, m_oldValue );
        else
            unsetEnv( m_name );
    }
    ScopedEnv( const ScopedEnv & ) = delete;
    ScopedEnv &operator=( const ScopedEnv & ) = delete;

  private:
    std::string m_name;
    bool m_hadValue;
    std::string m_oldValue;
};

} // namespace sicnu_test
