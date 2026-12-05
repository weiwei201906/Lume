// Single-threaded coroutine scheduler for the UI thread.
//
// The ready queue, frame waiters, and timer heap are intrusive: their nodes
// live in the coroutine promise, so scheduling does not allocate. The
// scheduler is not thread-safe and runs only inside the UI frame loop.
module;

#include <cassert>

export module lume.foundation.scheduler;

import std;
import lume.foundation.task;

export namespace lume {

struct FrameTiming {
  std::uint64_t frame_number = 0;
  std::chrono::nanoseconds timestamp{0};
  std::chrono::nanoseconds delta{0};
};

class CoroutineScheduler {
 public:
  CoroutineScheduler() = default;
  CoroutineScheduler(const CoroutineScheduler&) = delete;
  CoroutineScheduler& operator=(const CoroutineScheduler&) = delete;

  ~CoroutineScheduler() {
    DestroyPending();
  }

  [[nodiscard]] static auto Current() noexcept -> CoroutineScheduler* {
    return current_;
  }

  [[nodiscard]] auto Timing() const noexcept -> const FrameTiming& {
    return timing_;
  }

  // Starts a new frame. Expired timers and frame waiters are moved to the
  // ready queue before RunReady is called.
  void BeginFrame(std::chrono::nanoseconds timestamp) {
    assert(!running_ && "BeginFrame must not run inside RunReady");
    if (has_frame_) {
      timing_.delta = timestamp - timing_.timestamp;
    } else {
      timing_.delta = std::chrono::nanoseconds{0};
      has_frame_ = true;
    }
    timing_.timestamp = timestamp;
    ++timing_.frame_number;

    while (frame_waiters_head_ != nullptr) {
      PromiseBase::SchedulerNode* node = frame_waiters_head_;
      frame_waiters_head_ = node->next;
      node->next = nullptr;
      node->state = PromiseBase::WaitState::kNone;
      EnqueueReady(*node);
    }

    const std::chrono::nanoseconds now = timing_.timestamp;
    while (!timers_.empty() && timers_.front()->deadline <= now) {
      std::pop_heap(timers_.begin(), timers_.end(), TimerLater{});
      PromiseBase::SchedulerNode* node = timers_.back();
      timers_.pop_back();
      node->state = PromiseBase::WaitState::kNone;
      EnqueueReady(*node);
    }
  }

  // Takes ownership of a detached task. The scheduler destroys the frame when
  // the coroutine completes.
  void Schedule(Task<void> task) {
    assert(current_ == nullptr || current_ == this);
    auto handle = task.ReleaseHandle();
    if (handle == nullptr) {
      return;
    }
    PromiseBase& promise = handle.promise();
    promise.MarkDetached();
    PromiseBase::SchedulerNode& node = promise.Node();
    node.handle = handle;
    node.owner = &promise;
    EnqueueReady(node);
  }

  // Resumes ready coroutines up to the budget. Returns the number resumed.
  auto RunReady(std::size_t budget) -> std::size_t {
    assert(!running_ && "RunReady is not re-entrant");
    CoroutineScheduler* previous = current_;
    current_ = this;
    running_ = true;
    std::size_t resumed = 0;

    while (resumed < budget && ready_head_ != nullptr) {
      PromiseBase::SchedulerNode* node = PopReady();
      std::coroutine_handle<> handle = node->handle;
      if (handle == nullptr) {
        continue;
      }
      if (handle.done()) {
        if (node->owner->IsDetached()) {
          handle.destroy();
        }
        continue;
      }

      handle.resume();
      ++resumed;

      if (handle.done() && node->owner->IsDetached()) {
        handle.destroy();
      }
    }

    current_ = previous;
    running_ = false;
    return resumed;
  }

  // Wakes a coroutine that was parked by a non-scheduler awaitable, such as an
  // animation completion. The handle and owner must already be set on the
  // promise's scheduler node.
  void Resume(PromiseBase& promise) {
    assert(current_ == nullptr || current_ == this);
    PromiseBase::SchedulerNode& node = promise.Node();
    // kReady means another producer already queued the coroutine; the wake-up
    // is coalesced. Any waiting state means the caller used the wrong wake-up
    // path (for example, resuming a timer before its deadline).
    assert(node.state == PromiseBase::WaitState::kNone ||
           node.state == PromiseBase::WaitState::kReady);
    if (node.state == PromiseBase::WaitState::kNone) {
      EnqueueReady(node);
    }
  }

  template <typename Promise>
  void AddFrameWaiter(std::coroutine_handle<Promise> handle) {
    static_assert(std::is_base_of_v<PromiseBase, Promise>);
    PromiseBase::SchedulerNode& node = handle.promise().Node();
    assert(node.state == PromiseBase::WaitState::kNone);
    node.handle = handle;
    node.owner = &handle.promise();
    node.next = frame_waiters_head_;
    node.state = PromiseBase::WaitState::kFrame;
    frame_waiters_head_ = &node;
  }

  template <typename Promise>
  void AddTimer(std::coroutine_handle<Promise> handle, std::chrono::nanoseconds delay) {
    static_assert(std::is_base_of_v<PromiseBase, Promise>);
    PromiseBase::SchedulerNode& node = handle.promise().Node();
    assert(node.state == PromiseBase::WaitState::kNone);
    node.handle = handle;
    node.owner = &handle.promise();
    node.deadline = timing_.timestamp + delay;
    node.sequence = next_sequence_++;
    node.state = PromiseBase::WaitState::kTimer;
    timers_.push_back(&node);
    std::push_heap(timers_.begin(), timers_.end(), TimerLater{});
  }

 private:
  struct TimerLater {
    auto operator()(const PromiseBase::SchedulerNode* lhs,
                    const PromiseBase::SchedulerNode* rhs) const noexcept -> bool {
      if (lhs->deadline != rhs->deadline) {
        return lhs->deadline > rhs->deadline;
      }
      return lhs->sequence > rhs->sequence;
    }
  };

  void EnqueueReady(PromiseBase::SchedulerNode& node) {
    assert(node.state == PromiseBase::WaitState::kNone);
    node.state = PromiseBase::WaitState::kReady;
    node.next = nullptr;
    if (ready_tail_ != nullptr) {
      ready_tail_->next = &node;
    } else {
      ready_head_ = &node;
    }
    ready_tail_ = &node;
  }

  [[nodiscard]] auto PopReady() noexcept -> PromiseBase::SchedulerNode* {
    PromiseBase::SchedulerNode* node = ready_head_;
    ready_head_ = node->next;
    if (ready_head_ == nullptr) {
      ready_tail_ = nullptr;
    }
    node->next = nullptr;
    node->state = PromiseBase::WaitState::kNone;
    return node;
  }

  void DestroyPending() noexcept {
    // Ready and waiting detached tasks are owned by the scheduler. Non-detached
    // tasks are owned by their Task objects and must not be destroyed here.
    PromiseBase::SchedulerNode* node = ready_head_;
    while (node != nullptr) {
      PromiseBase::SchedulerNode* next = node->next;
      if (node->handle != nullptr && node->owner->IsDetached()) {
        node->handle.destroy();
      }
      node = next;
    }
    ready_head_ = nullptr;
    ready_tail_ = nullptr;

    node = frame_waiters_head_;
    while (node != nullptr) {
      PromiseBase::SchedulerNode* next = node->next;
      if (node->handle != nullptr && node->owner->IsDetached()) {
        node->handle.destroy();
      }
      node = next;
    }
    frame_waiters_head_ = nullptr;

    for (PromiseBase::SchedulerNode* timer : timers_) {
      if (timer->handle != nullptr && timer->owner->IsDetached()) {
        timer->handle.destroy();
      }
    }
    timers_.clear();
  }

  static thread_local CoroutineScheduler* current_;

  FrameTiming timing_{};
  bool has_frame_ = false;
  bool running_ = false;
  PromiseBase::SchedulerNode* ready_head_ = nullptr;
  PromiseBase::SchedulerNode* ready_tail_ = nullptr;
  PromiseBase::SchedulerNode* frame_waiters_head_ = nullptr;
  std::vector<PromiseBase::SchedulerNode*> timers_;
  std::uint64_t next_sequence_ = 0;
};

inline thread_local CoroutineScheduler* CoroutineScheduler::current_ = nullptr;

class NextFrameAwaiter {
 public:
  explicit NextFrameAwaiter(CoroutineScheduler& scheduler) noexcept : scheduler_(&scheduler) {}

  [[nodiscard]] auto await_ready() const noexcept -> bool {
    return false;
  }

  template <typename Promise>
  void await_suspend(std::coroutine_handle<Promise> handle) const {
    scheduler_->AddFrameWaiter(handle);
  }

  [[nodiscard]] auto await_resume() const noexcept -> FrameTiming {
    return scheduler_->Timing();
  }

 private:
  CoroutineScheduler* scheduler_;
};

[[nodiscard]] inline auto NextFrame() -> NextFrameAwaiter {
  auto* scheduler = CoroutineScheduler::Current();
  assert(scheduler != nullptr);
  return NextFrameAwaiter{*scheduler};
}

class SleepAwaiter {
 public:
  SleepAwaiter(CoroutineScheduler& scheduler, std::chrono::nanoseconds duration) noexcept
      : scheduler_(&scheduler), duration_(duration) {}

  [[nodiscard]] auto await_ready() const noexcept -> bool {
    return duration_.count() <= 0;
  }

  template <typename Promise>
  void await_suspend(std::coroutine_handle<Promise> handle) const {
    scheduler_->AddTimer(handle, duration_);
  }

  void await_resume() const noexcept {}

 private:
  CoroutineScheduler* scheduler_;
  std::chrono::nanoseconds duration_;
};

[[nodiscard]] inline auto Sleep(std::chrono::nanoseconds duration) -> SleepAwaiter {
  auto* scheduler = CoroutineScheduler::Current();
  assert(scheduler != nullptr);
  return SleepAwaiter{*scheduler, duration};
}

}  // namespace lume
