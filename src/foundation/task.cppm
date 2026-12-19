// Lazy, move-only coroutine tasks and the frame allocator used for their
// coroutine frames.
//
// Tasks run on the UI thread only. They never throw: a fallible operation
// returns a Result value instead. The scheduler owns detached tasks; a Task
// object owns its frame until it is awaited or released.
module;

#include <cassert>

export module lume.foundation.task;

import std;

export namespace lume {

// A small thread-local pool for coroutine frames. Frames are UI-thread
// objects, so a thread-local free list needs no synchronization.
class CoroutineFrameAllocator {
 public:
  static auto Instance() noexcept -> CoroutineFrameAllocator& {
    static thread_local CoroutineFrameAllocator instance;
    return instance;
  }

  CoroutineFrameAllocator(const CoroutineFrameAllocator&) = delete;
  CoroutineFrameAllocator& operator=(const CoroutineFrameAllocator&) = delete;

  [[nodiscard]] auto Allocate(std::size_t size) -> void* {
    const std::size_t index = ClassIndex(size);
    if (index == kLargeIndex) {
      return ::operator new(size);
    }
    FreeBlock* block = free_[index];
    if (block != nullptr) {
      free_[index] = block->next;
      return block;
    }
    auto* header =
        static_cast<BlockHeader*>(::operator new(sizeof(BlockHeader) + kClassSizes[index]));
    header->index = index;
    return header + 1;
  }

  void Deallocate(void* pointer, std::size_t size) noexcept {
    if (pointer == nullptr) {
      return;
    }
    const std::size_t index = ClassIndex(size);
    if (index == kLargeIndex) {
      ::operator delete(pointer);
      return;
    }
    auto* header = static_cast<BlockHeader*>(pointer) - 1;
    assert(header->index == index && "coroutine frame size class mismatch");
    auto* block = static_cast<FreeBlock*>(pointer);
    block->next = free_[index];
    free_[index] = block;
  }

 private:
  static constexpr std::size_t kClassCount = 4;
  static constexpr std::size_t kLargeIndex = kClassCount;
  static constexpr std::array<std::size_t, kClassCount> kClassSizes{64, 128, 256, 512};

  struct FreeBlock {
    FreeBlock* next = nullptr;
  };

  struct alignas(std::max_align_t) BlockHeader {
    std::size_t index = 0;
  };

  CoroutineFrameAllocator() = default;

  ~CoroutineFrameAllocator() {
    for (std::size_t index = 0; index < kClassCount; ++index) {
      FreeBlock* block = free_[index];
      while (block != nullptr) {
        FreeBlock* next = block->next;
        auto* header = reinterpret_cast<BlockHeader*>(block) - 1;
        ::operator delete(header);
        block = next;
      }
    }
  }

  [[nodiscard]] static auto ClassIndex(std::size_t size) noexcept -> std::size_t {
    for (std::size_t index = 0; index < kClassCount; ++index) {
      if (size <= kClassSizes[index]) {
        return index;
      }
    }
    return kLargeIndex;
  }

  std::array<FreeBlock*, kClassCount> free_{};
};

// The common promise state. Every Lume task promise derives from this type.
// The intrusive node lives in the coroutine frame, so scheduling a task does
// not allocate.
class PromiseBase {
 public:
  enum class WaitState : std::uint8_t {
    kNone,
    kReady,
    kFrame,
    kTimer,
    // Parked by a non-scheduler awaitable (for example an animation). The
    // scheduler keeps these nodes in its external-waiter list so destruction
    // can drop the owner's record and destroy the awaiting chain.
    kExternal,
  };

  // Invoked when a scheduler is destroyed while a waiter is still parked. The
  // callback detaches the waiter record from its owner before any frame is
  // destroyed; it must not resume or destroy the frame itself.
  using WaiterCleanup = void (*)(void* context, PromiseBase& promise) noexcept;

  struct SchedulerNode {
    SchedulerNode* next = nullptr;
    SchedulerNode* prev = nullptr;
    std::coroutine_handle<> handle{};
    PromiseBase* owner = nullptr;
    std::chrono::nanoseconds deadline{0};
    std::uint64_t sequence = 0;
    WaitState state = WaitState::kNone;
    WaiterCleanup cleanup = nullptr;
    void* cleanup_context = nullptr;
  };

  PromiseBase() = default;
  PromiseBase(const PromiseBase&) = delete;
  PromiseBase& operator=(const PromiseBase&) = delete;
  ~PromiseBase() = default;

  static auto operator new(std::size_t size) -> void* {
    return CoroutineFrameAllocator::Instance().Allocate(size);
  }

  static void operator delete(void* pointer, std::size_t size) noexcept {
    CoroutineFrameAllocator::Instance().Deallocate(pointer, size);
  }

  // Counts Task-contract violations on this thread: awaiting a moved-from,
  // released, or already-consumed Task/Awaiter, and resuming an Awaiter before
  // its task has completed. A default-constructed Task has no frame by design
  // and does not count. The counter is thread-local because tasks run on the UI
  // thread only. Both debug and release builds count the violation and continue
  // with the defined fallback (T{} or the default-initialized value) instead of
  // asserting or hanging. Mirrors Frame::reuse_violations.
  [[nodiscard]] static auto AwaitViolations() noexcept -> std::size_t {
    return await_violations_;
  }

  [[nodiscard]] auto Node() noexcept -> SchedulerNode& {
    return node_;
  }

  void SetContinuation(std::coroutine_handle<> continuation) noexcept {
    continuation_ = continuation;
  }

  [[nodiscard]] auto Continuation() const noexcept -> std::coroutine_handle<> {
    return continuation_;
  }

  // The promise of the coroutine that awaited this task, or nullptr for a task
  // scheduled directly by the scheduler. The chain from a suspended waiter to
  // its detached root lets scheduler destruction tear the whole chain down.
  void SetParent(PromiseBase* parent) noexcept {
    parent_ = parent;
  }

  [[nodiscard]] auto Parent() const noexcept -> PromiseBase* {
    return parent_;
  }

  void MarkDetached() noexcept {
    detached_ = true;
  }

  [[nodiscard]] auto IsDetached() const noexcept -> bool {
    return detached_;
  }

  // Shared final-suspend behavior: resume the awaiting coroutine, or return to
  // the runtime when the task was scheduled as a detached root.
  struct FinalAwaiter {
    [[nodiscard]] auto await_ready() const noexcept -> bool {
      return false;
    }

    template <typename Promise>
    auto await_suspend(std::coroutine_handle<Promise> handle) const noexcept
        -> std::coroutine_handle<> {
      static_assert(std::is_base_of_v<PromiseBase, Promise>);
      const std::coroutine_handle<> continuation = handle.promise().Continuation();
      return continuation != nullptr ? continuation : std::noop_coroutine();
    }

    void await_resume() const noexcept {}
  };

 private:
  template <typename>
  friend class Task;

  // Records an await violation for a Task or Task::Awaiter. Kept private so the
  // counter only changes at the defined fallback sites.
  static void RecordAwaitViolation() noexcept {
    ++await_violations_;
  }

  std::coroutine_handle<> continuation_{};
  PromiseBase* parent_ = nullptr;
  SchedulerNode node_{};
  bool detached_ = false;
  static thread_local std::size_t await_violations_;
};

inline thread_local std::size_t PromiseBase::await_violations_ = 0;

template <typename T>
class Task {
 public:
  struct promise_type;
  using Handle = std::coroutine_handle<promise_type>;

  class Awaiter {
   public:
    // `moved_from` marks a frame-less Awaiter created from a Task that was moved
    // from, released, or already consumed. It is still safe to resume, but the
    // violation is counted. A default-constructed Task supplies an empty
    // Awaiter that resumes with T{} without counting.
    explicit Awaiter(Handle handle, bool moved_from = false) noexcept
        : handle_(handle), moved_from_(moved_from) {}

    Awaiter(const Awaiter&) = delete;
    Awaiter& operator=(const Awaiter&) = delete;

    Awaiter(Awaiter&& other) noexcept
        : handle_(std::exchange(other.handle_, nullptr)),
          moved_from_(std::exchange(other.moved_from_, true)) {}

    Awaiter& operator=(Awaiter&& other) noexcept {
      if (this != &other) {
        Destroy();
        handle_ = std::exchange(other.handle_, nullptr);
        moved_from_ = std::exchange(other.moved_from_, true);
      }
      return *this;
    }

    ~Awaiter() {
      Destroy();
    }

    [[nodiscard]] auto await_ready() const noexcept -> bool {
      return handle_ == nullptr || handle_.done();
    }

    // Lume coroutines pass their typed handle so the child can record its
    // parent promise. A non-Lume coroutine awaiting a Task still works through
    // the erased-handle overload, without parent tracking.
    template <typename CallerPromise>
      requires std::is_base_of_v<PromiseBase, CallerPromise>
    auto await_suspend(std::coroutine_handle<CallerPromise> caller) noexcept
        -> std::coroutine_handle<> {
      if (handle_ == nullptr) {
        return caller;
      }
      handle_.promise().SetContinuation(caller);
      handle_.promise().SetParent(&caller.promise());
      return handle_;
    }

    auto await_suspend(std::coroutine_handle<> caller) noexcept -> std::coroutine_handle<> {
      if (handle_ == nullptr) {
        return caller;
      }
      handle_.promise().SetContinuation(caller);
      return handle_;
    }

    // A default-constructed or moved-from Task has no frame. Awaiting it
    // completes immediately with a default-constructed value instead of
    // dereferencing a null handle. Awaiting a moved-from Task (or a moved-from
    // Awaiter) is a contract violation and is counted in AwaitViolations();
    // calling await_resume() before the task completed is counted the same way.
    [[nodiscard]] auto await_resume() -> T {
      if (handle_ == nullptr) {
        if (moved_from_) {
          PromiseBase::RecordAwaitViolation();
        }
        return T{};
      }
      if (!handle_.done()) {
        PromiseBase::RecordAwaitViolation();
      }
      return std::move(handle_.promise().value_);
    }

   private:
    void Destroy() noexcept {
      if (handle_ != nullptr) {
        handle_.destroy();
        handle_ = nullptr;
      }
    }

    Handle handle_;
    bool moved_from_ = false;
  };

  struct promise_type : public PromiseBase {
    [[nodiscard]] auto get_return_object() noexcept -> Task {
      return Task{Handle::from_promise(*this)};
    }

    [[nodiscard]] auto initial_suspend() const noexcept -> std::suspend_always {
      return {};
    }

    [[nodiscard]] auto final_suspend() const noexcept -> PromiseBase::FinalAwaiter {
      return {};
    }

    void unhandled_exception() const noexcept {
      std::terminate();
    }

    template <typename U>
    void return_value(U&& value) {
      value_ = std::forward<U>(value);
    }

    T value_{};
  };

  Task() = default;

  explicit Task(Handle handle) noexcept : handle_(handle) {}

  Task(const Task&) = delete;
  Task& operator=(const Task&) = delete;

  Task(Task&& other) noexcept
      : handle_(std::exchange(other.handle_, nullptr)),
        moved_from_(std::exchange(other.moved_from_, true)) {}

  Task& operator=(Task&& other) noexcept {
    if (this != &other) {
      Destroy();
      handle_ = std::exchange(other.handle_, nullptr);
      moved_from_ = std::exchange(other.moved_from_, true);
    }
    return *this;
  }

  ~Task() {
    Destroy();
  }

  [[nodiscard]] auto Done() const noexcept -> bool {
    return handle_ == nullptr || handle_.done();
  }

  // Transfers frame ownership to the caller (the scheduler). The source Task is
  // left moved-from; awaiting it counts an await violation.
  [[nodiscard]] auto ReleaseHandle() noexcept -> Handle {
    moved_from_ = true;
    return std::exchange(handle_, nullptr);
  }

  auto operator co_await() && noexcept -> Awaiter {
    const bool was_moved_from = moved_from_;
    return Awaiter{ReleaseHandle(), was_moved_from};
  }

 private:
  void Destroy() noexcept {
    if (handle_ != nullptr) {
      handle_.destroy();
      handle_ = nullptr;
    }
  }

  Handle handle_{};
  bool moved_from_ = false;
};

template <>
class Task<void> {
 public:
  struct promise_type;
  using Handle = std::coroutine_handle<promise_type>;

  class Awaiter {
   public:
    explicit Awaiter(Handle handle, bool moved_from = false) noexcept
        : handle_(handle), moved_from_(moved_from) {}

    Awaiter(const Awaiter&) = delete;
    Awaiter& operator=(const Awaiter&) = delete;

    Awaiter(Awaiter&& other) noexcept
        : handle_(std::exchange(other.handle_, nullptr)),
          moved_from_(std::exchange(other.moved_from_, true)) {}

    Awaiter& operator=(Awaiter&& other) noexcept {
      if (this != &other) {
        Destroy();
        handle_ = std::exchange(other.handle_, nullptr);
        moved_from_ = std::exchange(other.moved_from_, true);
      }
      return *this;
    }

    ~Awaiter() {
      Destroy();
    }

    [[nodiscard]] auto await_ready() const noexcept -> bool {
      return handle_ == nullptr || handle_.done();
    }

    template <typename CallerPromise>
      requires std::is_base_of_v<PromiseBase, CallerPromise>
    auto await_suspend(std::coroutine_handle<CallerPromise> caller) noexcept
        -> std::coroutine_handle<> {
      if (handle_ == nullptr) {
        return caller;
      }
      handle_.promise().SetContinuation(caller);
      handle_.promise().SetParent(&caller.promise());
      return handle_;
    }

    auto await_suspend(std::coroutine_handle<> caller) noexcept -> std::coroutine_handle<> {
      if (handle_ == nullptr) {
        return caller;
      }
      handle_.promise().SetContinuation(caller);
      return handle_;
    }

    // A moved-from Awaiter, a moved-from Task, or premature completion is
    // counted exactly like the value-returning Awaiter; Task<void> has no value
    // to fall back to, so the count is the only observable result.
    void await_resume() noexcept {
      if (handle_ == nullptr) {
        if (moved_from_) {
          PromiseBase::RecordAwaitViolation();
        }
        return;
      }
      if (!handle_.done()) {
        PromiseBase::RecordAwaitViolation();
      }
    }

   private:
    void Destroy() noexcept {
      if (handle_ != nullptr) {
        handle_.destroy();
        handle_ = nullptr;
      }
    }

    Handle handle_;
    bool moved_from_ = false;
  };

  struct promise_type : public PromiseBase {
    [[nodiscard]] auto get_return_object() noexcept -> Task {
      return Task{Handle::from_promise(*this)};
    }

    [[nodiscard]] auto initial_suspend() const noexcept -> std::suspend_always {
      return {};
    }

    [[nodiscard]] auto final_suspend() const noexcept -> PromiseBase::FinalAwaiter {
      return {};
    }

    void unhandled_exception() const noexcept {
      std::terminate();
    }

    void return_void() const noexcept {}
  };

  Task() = default;

  explicit Task(Handle handle) noexcept : handle_(handle) {}

  Task(const Task&) = delete;
  Task& operator=(const Task&) = delete;

  Task(Task&& other) noexcept
      : handle_(std::exchange(other.handle_, nullptr)),
        moved_from_(std::exchange(other.moved_from_, true)) {}

  Task& operator=(Task&& other) noexcept {
    if (this != &other) {
      Destroy();
      handle_ = std::exchange(other.handle_, nullptr);
      moved_from_ = std::exchange(other.moved_from_, true);
    }
    return *this;
  }

  ~Task() {
    Destroy();
  }

  [[nodiscard]] auto Done() const noexcept -> bool {
    return handle_ == nullptr || handle_.done();
  }

  // Transfers frame ownership to the caller (the scheduler). The source Task is
  // left moved-from; awaiting it counts an await violation.
  [[nodiscard]] auto ReleaseHandle() noexcept -> Handle {
    moved_from_ = true;
    return std::exchange(handle_, nullptr);
  }

  auto operator co_await() && noexcept -> Awaiter {
    const bool was_moved_from = moved_from_;
    return Awaiter{ReleaseHandle(), was_moved_from};
  }

 private:
  void Destroy() noexcept {
    if (handle_ != nullptr) {
      handle_.destroy();
      handle_ = nullptr;
    }
  }

  Handle handle_{};
  bool moved_from_ = false;
};

}  // namespace lume
