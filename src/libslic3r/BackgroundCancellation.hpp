#pragma once

#include <boost/thread/thread.hpp>
#include <functional>
#include <utility>

namespace Slic3r {

// Print invalidations from another thread stop a background task before its
// inputs change. A worker repairing its own result must not wait for itself.
inline std::function<void()> worker_invalidation_callback(boost::thread::id worker, std::function<void()> stop)
{
    return [worker, stop = std::move(stop)] {
        if (boost::this_thread::get_id() != worker)
            stop();
    };
}

}
