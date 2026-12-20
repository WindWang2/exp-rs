// test_science_context_wave5_broker_lock.cpp — SP-07-F02 (#2313) regression, wave-5.
//
// ScienceContextBroker::synthesize() snapshots broker metadata under mMutex
// and releases it before resolver/router disk IO. An unrelated synthesize
// must complete while one caller is parked inside a (slow) asset resolver:
// under the pre-#2313 shape the whole body ran under mMutex, so an
// independent call waited for the blocked resolver to finish.
#include <catch2/catch_test_macros.hpp>

#include "science_context/agent_adapter.h"
#include "science_context/broker.h"
#include "science_context/bundle.h"
#include "scientific_state/asset_state_types.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

using namespace sicnu::science_context;
using namespace sicnu::science_context::agent_adapter;
using namespace sicnu::state;

namespace
{
struct ResolverGate
{
    std::mutex mutex;
    std::condition_variable cv;
    std::atomic<bool> entered{ false };
    std::atomic<bool> released{ false };
};
} // namespace

TEST_CASE( "TC_W5_SP07F02_BrokerLockDoesNotSpanResolverIO",
           "[science_context][concurrency][thread_safety][wave5]" )
{
    ScienceContextBroker testBroker;
    ScopedSharedBrokerOverride guard( &testBroker );

    auto gate = std::make_shared<ResolverGate>();
    testBroker.assets().setResolver( [gate]( const std::string &key ) -> PassportResolution {
        if ( key == "blocking-asset" )
        {
            gate->entered.store( true );
            std::unique_lock<std::mutex> lock( gate->mutex );
            // Bounded: a failed assertion must still let this thread join.
            gate->cv.wait_for( lock, std::chrono::seconds( 10 ),
                               [&] { return gate->released.load(); } );
        }
        RemoteSensingAssetState st;
        st.assetId = key;
        st.sensor.modality = Modality::Optical;
        return PassportResolution{ st, "", "" };
    } );

    std::atomic<bool> blockedDone{ false };
    std::thread blockedCaller( [&] {
        SynthesizeRequest req;
        req.goal = "park inside the asset resolver";
        req.intent = "ndvi";
        req.assetKeys = { "blocking-asset" };
        req.useCache = false;
        const SynthesizeResult res = testBroker.synthesize( req );
        (void)res;
        blockedDone.store( true );
    } );

    // Wait until thread A is provably parked inside the resolver. The entry
    // window is generous (10 s) for heavily loaded hosts — still far under
    // the 120 s ctest timeout and independent of the 8 s/10 s bounds below.
    for ( int i = 0; i < 2000 && !gate->entered.load(); ++i )
        std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
    REQUIRE( gate->entered.load() );

    // An independent request (no assets, builtin route) must finish while
    // thread A is still blocked. The 8 s bound sits under the resolver's
    // 10 s deadline: under the old shape this call waited out the deadline.
    SynthesizeRequest independent;
    independent.goal = "compute ndvi for vegetation";
    independent.intent = "ndvi";
    independent.useCache = false;
    const auto started = std::chrono::steady_clock::now();
    const SynthesizeResult independentResult = testBroker.synthesize( independent );
    const auto elapsedMs =
        std::chrono::duration_cast<std::chrono::milliseconds>( std::chrono::steady_clock::now() - started )
            .count();
    (void)independentResult;

    CHECK( elapsedMs < 8000 );
    CHECK( gate->released.load() == false ); // A never finished: B did not piggyback
    CHECK( blockedDone.load() == false );

    gate->released.store( true );
    gate->cv.notify_all();
    blockedCaller.join();
    CHECK( blockedDone.load() );
}
