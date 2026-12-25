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

// Opaque liveness token owned by a CoroutineScheduler. Awaiters parked outside
// the scheduler's own lists (for example animation waiters) keep a weak
// reference so a retained controller can check that its scheduler is still
// alive before it resumes a promise pointer.
class SchedulerLifetime {
 public:
  SchedulerLifetime() = default;
  SchedulerLifetime(const SchedulerLifetime&) = delete;
  SchedulerLifetime& operator=(const SchedulerLifetime&) = delete;
  SchedulerLifetime(SchedulerLifetime&&) = delete;
  SchedulerLifetime& operator=(SchedulerLifetime&&) = delete;
};

class CoroutineScheduler {
 public:
  CoroutineScheduler() = default;
  CoroutineScheduler(const CoroutineScheduler&) = delete;
  CoroutineScheduler& operator=(const CoroutineScheduler&) = delete;

  ~CoroutineScheduler() {
    // Expire first: a controller destroyed while pending frames are torn down
    // must see a dead token and stay away from this scheduler.
    lifetime_.reset();
    DestroyPending();
  }

  [[nodiscard]] static auto Current() noexcept -> CoroutineScheduler* {
    return current_;
  }

  // A weak reference that expires when this scheduler is destroyed.
  [[nodiscard]] auto Lifetime() const noexcept -> std::weak_ptr<SchedulerLifetime> {
    return lifetime_;
  }

  [[nodiscard]] auto Timing() const noexcept -> const FrameTiming& {
    return timing_;
  }

  // Counts refused Resume() calls on this scheduler: a node parked in a
  // scheduler wait list (kFrame or kTimer), a node with no handle or owner, or a
  // Resume() invoked while a different scheduler is running. A refused call
  // leaves the wait lists unchanged; the coroutine is still woken through its
  // normal path (BeginFrame for frame/timer waiters, a later valid Resume for
  // external or explicitly woken waiters). Mirrors Frame::reuse_violations:
  // every build counts the violation and fails closed instead of asserting.
  [[nodiscard]] auto ResumeViolations() const noexcept -> std::size_t {
    return resume_violations_;
  }

  // Counts refused waiter registrations on this scheduler: AddFrameWaiter,
  // AddTimer, AddExternalWaiter, and the internal ready-queue push require a
  // node in WaitState::kNone. A handle that is null or whose node is already
  // queued or parked in any list (kReady, kFrame, kTimer, or kExternal) is
  // refused and counted instead of being linked a second time; every list, the
  // node's existing state, and its registration fields stay untouched, so the
  // original registration still wakes the coroutine through its normal path.
  // This is the registration-path counterpart of ResumeViolations() and is
  // enforced in every build, not only under assert. Valid registrations are
  // unchanged and never increment the counter.
  [[nodiscard]] auto WaiterViolations() const noexcept -> std::size_t {
    return waiter_violations_;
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
      // Resolve the detached root before resuming: for a non-detached child the
      // handle and node may be destroyed by the parent's Task::Awaiter during
      // resume, but the detached root stays alive until the scheduler destroys
      // it. Only the scheduler may destroy that root.
      PromiseBase* root = RootPromise(node->owner);
      if (handle.done()) {
        DestroyIfDone(root);
        continue;
      }

      handle.resume();
      ++resumed;
      DestroyIfDone(root);
    }

    current_ = previous;
    running_ = false;
    return resumed;
  }

  // Wakes a coroutine that was parked by a non-scheduler awaitable, such as an
  // animation completion. The handle and owner must already be set on the
  // promise's scheduler node. External waiters are unlinked from the waiter
  // registry before they are queued so a later scheduler teardown cannot touch
  // a controller record that is already being resumed.
  //
  // Resume may be called from inside RunReady of this scheduler or from outside
  // any scheduler. A call made from inside a different scheduler's RunReady is
  // refused and counted. A node that is already queued (kReady) coalesces the
  // wake-up. Any other waiting state (kFrame or kTimer) means the caller used
  // the wrong wake-up path, for example resuming a timer before its deadline:
  // the call is refused and counted, and the node stays in its scheduler list so
  // BeginFrame still resumes it at the scheduled time. A node with no handle or
  // owner cannot be resumed and is counted instead of queued. Refused calls
  // never mutate the wait lists.
  void Resume(PromiseBase& promise) {
    if (current_ != nullptr && current_ != this) {
      ++resume_violations_;
      return;
    }
    PromiseBase::SchedulerNode& node = promise.Node();
    if (node.handle == nullptr || node.owner == nullptr) {
      ++resume_violations_;
      return;
    }
    if (node.state == PromiseBase::WaitState::kExternal) {
      UnlinkExternal(node);
      EnqueueReady(node);
      return;
    }
    if (node.state == PromiseBase::WaitState::kReady) {
      // Another producer already queued this coroutine; coalesce the wake-up.
      return;
    }
    if (node.state == PromiseBase::WaitState::kNone) {
      EnqueueReady(node);
      return;
    }
    // kFrame or kTimer: the caller used the wrong wake-up path. Fail closed:
    // leave the node in its scheduler list and let BeginFrame wake it.
    ++resume_violations_;
  }

  template <typename Promise>
  void AddFrameWaiter(std::coroutine_handle<Promise> handle) {
    static_assert(std::is_base_of_v<PromiseBase, Promise>);
    if (handle == nullptr) {
      ++waiter_violations_;
      return;
    }
    PromiseBase::SchedulerNode& node = handle.promise().Node();
    if (node.state != PromiseBase::WaitState::kNone) {
      // Already queued or parked: linking the node into a second list would
      // corrupt both. Fail closed and keep the original registration.
      ++waiter_violations_;
      return;
    }
    node.handle = handle;
    node.owner = &handle.promise();
    node.next = frame_waiters_head_;
    node.state = PromiseBase::WaitState::kFrame;
    frame_waiters_head_ = &node;
  }

  template <typename Promise>
  void AddTimer(std::coroutine_handle<Promise> handle, std::chrono::nanoseconds delay) {
    static_assert(std::is_base_of_v<PromiseBase, Promise>);
    if (handle == nullptr) {
      ++waiter_violations_;
      return;
    }
    PromiseBase::SchedulerNode& node = handle.promise().Node();
    if (node.state != PromiseBase::WaitState::kNone) {
      // Already queued or parked: a second heap entry would wake the same
      // promise twice and corrupt the heap. Fail closed and keep the original
      // registration.
      ++waiter_violations_;
      return;
    }
    node.handle = handle;
    node.owner = &handle.promise();
    node.deadline = timing_.timestamp + delay;
    node.sequence = next_sequence_++;
    node.state = PromiseBase::WaitState::kTimer;
    timers_.push_back(&node);
    std::push_heap(timers_.begin(), timers_.end(), TimerLater{});
  }

  // Registers a coroutine parked by a non-scheduler awaitable (for example an
  // animation). `cleanup` is called with `context` when the scheduler is
  // destroyed so the owner can drop its waiter record. Unlike ready, frame,
  // and timer waiters, external waiters are not moved by BeginFrame; their
  // owner wakes them through Resume().
  template <typename Promise>
  void AddExternalWaiter(std::coroutine_handle<Promise> handle, PromiseBase::WaiterCleanup cleanup,
                         void* context) {
    static_assert(std::is_base_of_v<PromiseBase, Promise>);
    if (handle == nullptr) {
      ++waiter_violations_;
      return;
    }
    PromiseBase& promise = handle.promise();
    PromiseBase::SchedulerNode& node = promise.Node();
    if (node.state != PromiseBase::WaitState::kNone) {
      // Already queued or parked: linking the node into the external list
      // would corrupt the other list and the external links. Fail closed and
      // keep the original registration.
      ++waiter_violations_;
      return;
    }
    node.handle = handle;
    node.owner = &promise;
    node.prev = external_tail_;
    node.next = nullptr;
    node.cleanup = cleanup;
    node.cleanup_context = context;
    node.state = PromiseBase::WaitState::kExternal;
    if (external_tail_ != nullptr) {
      external_tail_->next = &node;
    } else {
      external_head_ = &node;
    }
    external_tail_ = &node;
  }

  // Unregisters an external waiter without resuming it. A detached root frame
  // is destroyed; a frame still owned by a parent Task is left to its owner.
  void CancelExternalWaiter(PromiseBase& promise) noexcept {
    PromiseBase::SchedulerNode& node = promise.Node();
    if (node.state != PromiseBase::WaitState::kExternal) {
      return;
    }
    UnlinkExternal(node);
    DestroyDetachedRoot(&promise);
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

  // Links a node into the ready queue. The caller must have unlinked the node
  // from any other list and transitioned it to kNone first; a node that is
  // already queued or parked is refused and counted rather than linked twice
  // (which would build a cycle or hand the same promise to RunReady twice).
  // The callers that transition nodes (BeginFrame, Schedule, Resume) have
  // already checked their own preconditions, so a refusal here means internal
  // state was corrupted; failing closed keeps the queue intact.
  void EnqueueReady(PromiseBase::SchedulerNode& node) {
    if (node.state != PromiseBase::WaitState::kNone) {
      ++waiter_violations_;
      return;
    }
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

  // Unlinks an external waiter node and clears its registration fields. The
  // frame itself is not touched.
  void UnlinkExternal(PromiseBase::SchedulerNode& node) noexcept {
    if (node.prev != nullptr) {
      node.prev->next = node.next;
    } else {
      external_head_ = node.next;
    }
    if (node.next != nullptr) {
      node.next->prev = node.prev;
    } else {
      external_tail_ = node.prev;
    }
    node.prev = nullptr;
    node.next = nullptr;
    node.cleanup = nullptr;
    node.cleanup_context = nullptr;
    node.state = PromiseBase::WaitState::kNone;
  }

  // Walks the await chain from a suspended frame to the task the scheduler
  // scheduled. A detached root has no parent and returns itself.
  [[nodiscard]] static auto RootPromise(PromiseBase* promise) noexcept -> PromiseBase* {
    if (promise == nullptr) {
      return nullptr;
    }
    PromiseBase* root = promise;
    while (root->Parent() != nullptr) {
      root = root->Parent();
    }
    return root;
  }

  // Destroys the detached root that owns `promise`. A frame still owned by a
  // parent Task (not detached) is left for its owner to destroy.
  static void DestroyDetachedRoot(PromiseBase* promise) noexcept {
    PromiseBase* root = RootPromise(promise);
    if (root == nullptr || !root->IsDetached()) {
      return;
    }
    std::coroutine_handle<> handle = root->Node().handle;
    if (handle != nullptr) {
      handle.destroy();
    }
  }

  // Destroys a detached root only when it has reached its final suspend. Used
  // after resuming a ready frame: the root may have suspended again on another
  // awaitable instead of completing, and must stay alive in that case.
  static void DestroyIfDone(PromiseBase* root) noexcept {
    if (root == nullptr || !root->IsDetached()) {
      return;
    }
    std::coroutine_handle<> handle = root->Node().handle;
    if (handle != nullptr && handle.done()) {
      handle.destroy();
    }
  }

  void DestroyPending() noexcept {
    // External waiters are detached from their owners before any frame is
    // destroyed. A controller destructor would otherwise unregister its
    // remaining waiters and mutate the external list while it is being torn
    // down.
    for (PromiseBase::SchedulerNode* node = external_head_; node != nullptr;) {
      PromiseBase::SchedulerNode* next = node->next;
      if (node->cleanup != nullptr && node->owner != nullptr) {
        PromiseBase::WaiterCleanup cleanup = node->cleanup;
        void* context = node->cleanup_context;
        node->cleanup = nullptr;
        node->cleanup_context = nullptr;
        cleanup(context, *node->owner);
      }
      node = next;
    }
    for (PromiseBase::SchedulerNode* node = external_head_; node != nullptr;) {
      PromiseBase::SchedulerNode* next = node->next;
      DestroyDetachedRoot(node->owner);
      node = next;
    }
    external_head_ = nullptr;
    external_tail_ = nullptr;

    // Ready and waiting detached tasks are owned by the scheduler. Non-detached
    // tasks are owned by their Task objects and must not be destroyed directly;
    // destroying their detached root tears down the whole chain.
    PromiseBase::SchedulerNode* node = ready_head_;
    while (node != nullptr) {
      PromiseBase::SchedulerNode* next = node->next;
      DestroyDetachedRoot(node->owner);
      node = next;
    }
    ready_head_ = nullptr;
    ready_tail_ = nullptr;

    node = frame_waiters_head_;
    while (node != nullptr) {
      PromiseBase::SchedulerNode* next = node->next;
      DestroyDetachedRoot(node->owner);
      node = next;
    }
    frame_waiters_head_ = nullptr;

    for (PromiseBase::SchedulerNode* timer : timers_) {
      DestroyDetachedRoot(timer->owner);
    }
    timers_.clear();
  }

  static thread_local CoroutineScheduler* current_;

  FrameTiming timing_{};
  bool has_frame_ = false;
  bool running_ = false;
  std::size_t resume_violations_ = 0;
  std::size_t waiter_violations_ = 0;
  PromiseBase::SchedulerNode* ready_head_ = nullptr;
  PromiseBase::SchedulerNode* ready_tail_ = nullptr;
  PromiseBase::SchedulerNode* frame_waiters_head_ = nullptr;
  PromiseBase::SchedulerNode* external_head_ = nullptr;
  PromiseBase::SchedulerNode* external_tail_ = nullptr;
  std::vector<PromiseBase::SchedulerNode*> timers_;
  std::shared_ptr<SchedulerLifetime> lifetime_ = std::make_shared<SchedulerLifetime>();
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
