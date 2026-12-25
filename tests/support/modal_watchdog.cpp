// tests/support/modal_watchdog.cpp — offscreen modal-hang watchdog (#2355).
//
// The full-shell GUI tests run with QT_QPA_PLATFORM=offscreen, where no human
// ever answers a modal prompt. A close path that goes through
// QgisDesktopWindow::checkUnsavedChanges() (QMessageBox::question in a nested
// QDialog::exec loop) then blocks forever in ppoll — the "GUI test hang"
// family that stalled every full census: the process sits at zero CPU with no
// crash, no output, and no way forward. Evidence chain: gdb capture of the
// hung process showed the main thread in QDialog::exec() ← checkUnsavedChanges
// ← closeEvent.
//
// Production behavior is correct — a desktop application must ask before
// dropping unsaved work. What is missing is test infrastructure: no offscreen
// prompt should ever wait for input that cannot come. This watchdog is a
// Catch2 listener riding the same object-library vehicle as the crash
// reporter. A repeating timer inspects QApplication::activeModalWidget();
// legitimately-armed test prompts are dismissed by their own zero/millisecond
// timers, so a modal that survives six seconds is stuck by definition. The
// watchdog then answers it the way a test always would: Discard on an
// unsaved-changes message box (a plain reject maps to Cancel there, which
// aborts the close and re-arms the prompt — an infinite loop), reject()
// everywhere else. Every intervention is printed to stderr with the test case
// name, so the dismissal is evidence in the ctest log rather than silent.
//
// The watchdog objects link only into Qt-Widgets test flavors
// (sicnu_add_test): light contract tests never load Qt6Widgets and must not
// gain a link dependency on it.

#if defined( __linux__ ) || defined( _WIN32 )

#include <catch2/catch_test_case_info.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <QApplication>
#include <QCoreApplication>
#include <QPointer>
#include <QThread>
#include <QDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

#include <cstdio>
#include <string>

namespace sicnu::test::modalwatchdog
{
  namespace
  {
    // A stuck modal is one still open after this many consecutive sightings
    // at the poll interval — six seconds, two orders of magnitude past the
    // millisecond timers tests arm to dismiss their own prompts.
    constexpr int kStuckSightings = 4;
    constexpr int kPollMs = 1500;

    std::string g_caseName;
    QPointer<QWidget> g_lastModal = nullptr;
    int g_sightings = 0;

    void answerStuckModal( QWidget *modal )
    {
      std::fprintf( stderr,
                    "[modal-watchdog] modal dialog stuck for >= 6 s in test case \"%s\"; answering it offscreen-style\n",
                    g_caseName.c_str() );
      if ( auto *box = qobject_cast<QMessageBox *>( modal ) )
      {
        if ( QAbstractButton *discard = box->button( QMessageBox::Discard ) )
        {
          std::fprintf( stderr, "[modal-watchdog] clicking Discard\n" );
          discard->click();
          return;
        }
      }
      std::fprintf( stderr, "[modal-watchdog] rejecting the dialog\n" );
      if ( auto *dialog = qobject_cast<QDialog *>( modal ) )
        dialog->reject();
      else
        modal->close();
    }

    void poll()
    {
      auto *app = qobject_cast<QApplication *>( QCoreApplication::instance() );
      if ( app == nullptr || QThread::currentThread() != app->thread() )
      {
        g_lastModal = nullptr;
        g_sightings = 0;
        return;
      }
      QWidget *modal = QApplication::activeModalWidget();
      if ( modal == nullptr )
      {
        g_lastModal = nullptr;
        g_sightings = 0;
        return;
      }
      if ( modal == g_lastModal )
        ++g_sightings;
      else
      {
        g_lastModal = modal;
        g_sightings = 1;
      }
      if ( g_sightings >= kStuckSightings )
      {
        answerStuckModal( modal );
        g_lastModal = nullptr;
        g_sightings = 0;
      }
    }

    class ModalWatchdog final : public Catch::EventListenerBase
    {
      public:
        using EventListenerBase::EventListenerBase;

        void testCaseStarting( Catch::TestCaseInfo const &info ) override
        {
          g_caseName = std::string( info.name );
          g_lastModal = nullptr;
          g_sightings = 0;
          // Created on first use — by then QApplication exists in every
          // Qt-linked consumer — and parentless so it lives for the whole
          // run. The timer fires inside whatever event loop is spinning,
          // including the nested loop of a stuck modal exec().
          static QTimer *timer = nullptr;
          // qApp is a static_cast macro that is non-null even for a plain
          // QCoreApplication; guard with qobject_cast or activeModalWidget()
          // dereferences non-GUI application state and segfaults.
          if ( timer == nullptr &&
               qobject_cast<QApplication *>( QCoreApplication::instance() ) != nullptr )
          {
            // Deferred until a QApplication exists — fixtures create it after
            // the first case has already started.
            timer = new QTimer();
            timer->setInterval( kPollMs );
            QObject::connect( timer, &QTimer::timeout, [] { poll(); } );
            timer->start();
          }
        }
    };
  } // namespace
} // namespace sicnu::test::modalwatchdog

CATCH_REGISTER_LISTENER( sicnu::test::modalwatchdog::ModalWatchdog )

#endif
