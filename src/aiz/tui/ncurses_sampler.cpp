#include "ncurses_sampler.h"
#include "../metrics/polling.h"

#include <condition_variable>
#include <mutex>
#include <utility>

namespace aiz::ncurses {

GpuTelemetrySampler::GpuTelemetrySampler(unsigned gpuCount, GpuInventory inventory, Read read)
    : gpuCount_(gpuCount), inventory_(std::move(inventory)), read_(std::move(read)) {}

void GpuTelemetrySampler::start(Publish publish) {
  if (worker_.joinable()) return;
  worker_ = std::jthread([this, publish = std::move(publish)](std::stop_token stop) {
    std::optional<metrics::GpuReader> reader;
    std::mutex mutex;
    std::condition_variable_any wake;
    auto next = std::chrono::steady_clock::now();
    while (!stop.stop_requested()) {
      try {
        GpuPoll poll;
        poll.devices.resize(gpuCount_);
        for (unsigned i = 0; i < gpuCount_ && !stop.stop_requested(); ++i) {
          try {
            if (!read_ && !reader) reader.emplace(inventory_.nvmlCount, inventory_.drm);
            poll.devices[i] = read_ ? read_(i) : reader->read(i);
          } catch (...) {
            // Keep the gap on this adapter and continue sampling the others.
            poll.devices[i].reset();
          }
        }
        if (stop.stop_requested()) break;
        poll.acquired = std::chrono::steady_clock::now();
        poll.wallTime = std::chrono::system_clock::now();
        poll.sequence = ++sequence_;
        publish(std::move(poll));
      } catch (...) {
        // A failed publication will age out. Retry on the next deadline.
      }
      next = metrics::nextPoll(next, interval);
      std::unique_lock lock(mutex);
      wake.wait_until(lock, stop, next, [] { return false; });
    }
  });
}

void GpuTelemetrySampler::stop() {
  worker_.request_stop();
  if (worker_.joinable()) worker_.join();
}

}  // namespace aiz::ncurses
