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

  void Release(std::ptrdiff_t count = 1) noexcept {
    semaphore_.release(count);
  }

  void Acquire() noexcept {
    semaphore_.acquire();
  }

  [[nodiscard]] auto TryAcquire() noexcept -> bool {
    return semaphore_.try_acquire();
  }

  template <typename Rep, typename Period>
  [[nodiscard]] auto TryAcquireFor(std::chrono::duration<Rep, Period> timeout) -> bool {
    return semaphore_.try_acquire_for(timeout);
  }

  template <typename Clock, typename Duration>
  [[nodiscard]] auto TryAcquireUntil(std::chrono::time_point<Clock, Duration> deadline) -> bool {
    return semaphore_.try_acquire_until(deadline);
  }

 private:
  std::counting_semaphore<> semaphore_{0};
};

}  // namespace lume
