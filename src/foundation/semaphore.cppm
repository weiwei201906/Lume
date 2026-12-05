// A small counting semaphore used for wake-ups between the UI thread and the
// render thread. The semaphore carries no data; queues carry the payloads.
export module lume.foundation.semaphore;

import std;

export namespace lume {

class Semaphore {
 public:
  Semaphore() = default;
  Semaphore(const Semaphore&) = delete;
  Semaphore& operator=(const Semaphore&) = delete;
  Semaphore(Semaphore&&) = delete;
  Semaphore& operator=(Semaphore&&) = delete;

  ~Semaphore() = default;

  // Release is a wake-up hint; it carries no payload. Stop() releases both
  // semaphores so a thread blocked in either wait can observe the stop flag.
  void Release(std::ptrdiff_t count = 1) noexcept {
    semaphore_.release(count);
  }

  template <typename Rep, typename Period>
  [[nodiscard]] auto TryAcquireFor(std::chrono::duration<Rep, Period> timeout) -> bool {
    return semaphore_.try_acquire_for(timeout);
  }

 private:
  std::counting_semaphore<> semaphore_{0};
};

}  // namespace lume
