#pragma once

#include <QFuture>
#include <QPromise>
#include <QThreadPool>

#include <memory>
#include <type_traits>
#include <utility>

// Runs `work()` on `pool`, then `done(result)` on `owner`'s thread, unless `owner` is destroyed by then. `work` can
// outlive `owner`, so it must not use it. `work` is skipped when `wanted()` is false just before it would run.
template<typename Work, typename Done, typename Wanted>
auto callOnPool(QThreadPool &pool, QObject *owner, Work work, Done done, Wanted wanted)
{
    using Result = std::invoke_result_t<Work>;
    auto promise = std::make_shared<QPromise<Result>>();
    QFuture<Result> call = promise->future();
    // This is safe even if `owner` is destroyed just as the call ends, because Qt synchronizes the two.
    call.then(owner, [done = std::move(done)](const Result &result) { done(result); });
    // If the work never runs, the promise is destroyed, which cancels the call.
    pool.start([promise, wanted = std::move(wanted), work = std::move(work)] {
        if (!wanted())
            return;
        promise->start();
        promise->addResult(work());
        promise->finish();
    });
    return call;
}

template<typename Work, typename Done>
auto callOnPool(QThreadPool &pool, QObject *owner, Work work, Done done)
{
    return callOnPool(pool, owner, std::move(work), std::move(done), [] { return true; });
}
