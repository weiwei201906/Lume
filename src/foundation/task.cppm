// Lazy, move-only coroutine tasks and the frame allocator used for their
// coroutine frames.
//
// Tasks run on the UI thread only. They never throw: a fallible operation
// returns a Result value instead. The scheduler owns detached tasks; a Task
// object owns its frame until it is awaited or released.
export module lume.foundation.task;

import std;

export namespace lume {

// Shared cancellation state. Tokens are copied cheaply; the last copy releases
// the state.
class CancelToken {
 public:
  CancelToken() = default;

  [[nodiscard]] auto IsCancelled() const noexcept -> bool {
    return state_ != nullptr && state_->cancelled.load(std::memory_order_acquire);
  }

  void Cancel() noexcept {
    if (state_ != nullptr) {
      state_->cancelled.store(true, std::memory_order_release);
    }
  }

 private:
  struct State {
    std::atomic<bool> cancelled{false};
  };

  std::shared_ptr<State> state_;
};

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
    ++allocations_;
    if (index == kLargeIndex) {
      return ::operator new(size);
    }
    FreeBlock* block = free_[index];
    if (block != nullptr) {
      free_[index] = block->next;
      ++pool_hits_;
      return block;
    }
    return ::operator new(kClassSizes[index]);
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
    auto* block = static_cast<FreeBlock*>(pointer);
    block->next = free_[index];
    free_[index] = block;
    ++pool_returns_;
  }

  [[nodiscard]] auto Allocations() const noexcept -> std::uint64_t {
    return allocations_;
  }

  [[nodiscard]] auto PoolHits() const noexcept -> std::uint64_t {
    return pool_hits_;
  }

  [[nodiscard]] auto PoolReturns() const noexcept -> std::uint64_t {
    return pool_returns_;
  }

 private:
  static constexpr std::size_t kClassCount = 4;
  static constexpr std::size_t kLargeIndex = kClassCount;
  static constexpr std::array<std::size_t, kClassCount> kClassSizes{64, 128, 256, 512};

  struct FreeBlock {
    FreeBlock* next = nullptr;
  };

  CoroutineFrameAllocator() = default;

  ~CoroutineFrameAllocator() {
    for (std::size_t index = 0; index < kClassCount; ++index) {
      FreeBlock* block = free_[index];
      while (block != nullptr) {
        FreeBlock* next = block->next;
        ::operator delete(block);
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
  std::uint64_t allocations_ = 0;
  std::uint64_t pool_hits_ = 0;
  std::uint64_t pool_returns_ = 0;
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
  };

  struct SchedulerNode {
    SchedulerNode* next = nullptr;
    std::coroutine_handle<> handle{};
    PromiseBase* owner = nullptr;
    std::chrono::nanoseconds deadline{0};
    std::uint64_t sequence = 0;
    WaitState state = WaitState::kNone;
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

  [[nodiscard]] auto Node() noexcept -> SchedulerNode& {
    return node_;
  }

  void SetContinuation(std::coroutine_handle<> continuation) noexcept {
    continuation_ = continuation;
  }

  [[nodiscard]] auto Continuation() const noexcept -> std::coroutine_handle<> {
    return continuation_;
  }

  void MarkDetached() noexcept {
    detached_ = true;
  }

  [[nodiscard]] auto IsDetached() const noexcept -> bool {
    return detached_;
  }

 private:
  std::coroutine_handle<> continuation_{};
  SchedulerNode node_{};
  bool detached_ = false;
};

template <typename T>
class Task {
 public:
  struct promise_type;
  using Handle = std::coroutine_handle<promise_type>;

  class Awaiter {
   public:
    explicit Awaiter(Handle handle) noexcept : handle_(handle) {}

    Awaiter(const Awaiter&) = delete;
    Awaiter& operator=(const Awaiter&) = delete;

    Awaiter(Awaiter&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}

    Awaiter& operator=(Awaiter&& other) noexcept {
      if (this != &other) {
        Destroy();
        handle_ = std::exchange(other.handle_, nullptr);
      }
      return *this;
    }

    ~Awaiter() {
      Destroy();
    }

    [[nodiscard]] auto await_ready() const noexcept -> bool {
      return handle_ == nullptr || handle_.done();
    }

    auto await_suspend(std::coroutine_handle<> caller) noexcept -> std::coroutine_handle<> {
      if (handle_ == nullptr) {
        return caller;
      }
      handle_.promise().SetContinuation(caller);
      return handle_;
    }

    [[nodiscard]] auto await_resume() -> T {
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
  };

  struct promise_type : public PromiseBase {
    struct FinalAwaiter {
      [[nodiscard]] auto await_ready() const noexcept -> bool {
        return false;
      }

      auto await_suspend(std::coroutine_handle<promise_type> handle) const noexcept
          -> std::coroutine_handle<> {
        const std::coroutine_handle<> continuation = handle.promise().Continuation();
        return continuation != nullptr ? continuation : std::noop_coroutine();
      }

      void await_resume() const noexcept {}
    };

    [[nodiscard]] auto get_return_object() noexcept -> Task {
      return Task{Handle::from_promise(*this)};
    }

    [[nodiscard]] auto initial_suspend() const noexcept -> std::suspend_always {
      return {};
    }

    [[nodiscard]] auto final_suspend() const noexcept -> FinalAwaiter {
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

  Task(Task&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}

  Task& operator=(Task&& other) noexcept {
    if (this != &other) {
      Destroy();
      handle_ = std::exchange(other.handle_, nullptr);
    }
    return *this;
  }

  ~Task() {
    Destroy();
  }

  [[nodiscard]] auto Done() const noexcept -> bool {
    return handle_ == nullptr || handle_.done();
  }

  [[nodiscard]] auto GetHandle() const noexcept -> Handle {
    return handle_;
  }

  // Transfers frame ownership to the caller (the scheduler).
  [[nodiscard]] auto ReleaseHandle() noexcept -> Handle {
    return std::exchange(handle_, nullptr);
  }

  auto operator co_await() && noexcept -> Awaiter {
    return Awaiter{ReleaseHandle()};
  }

 private:
  void Destroy() noexcept {
    if (handle_ != nullptr) {
      handle_.destroy();
      handle_ = nullptr;
    }
  }

  Handle handle_{};
};

template <>
class Task<void> {
 public:
  struct promise_type;
  using Handle = std::coroutine_handle<promise_type>;

  class Awaiter {
   public:
    explicit Awaiter(Handle handle) noexcept : handle_(handle) {}

    Awaiter(const Awaiter&) = delete;
    Awaiter& operator=(const Awaiter&) = delete;

    Awaiter(Awaiter&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}

    Awaiter& operator=(Awaiter&& other) noexcept {
      if (this != &other) {
        Destroy();
        handle_ = std::exchange(other.handle_, nullptr);
      }
      return *this;
    }

    ~Awaiter() {
      Destroy();
    }

    [[nodiscard]] auto await_ready() const noexcept -> bool {
      return handle_ == nullptr || handle_.done();
    }

    auto await_suspend(std::coroutine_handle<> caller) noexcept -> std::coroutine_handle<> {
      if (handle_ == nullptr) {
        return caller;
      }
      handle_.promise().SetContinuation(caller);
      return handle_;
    }

    void await_resume() noexcept {}

   private:
    void Destroy() noexcept {
      if (handle_ != nullptr) {
        handle_.destroy();
        handle_ = nullptr;
      }
    }

    Handle handle_;
  };

  struct promise_type : public PromiseBase {
    struct FinalAwaiter {
      [[nodiscard]] auto await_ready() const noexcept -> bool {
        return false;
      }

      auto await_suspend(std::coroutine_handle<promise_type> handle) const noexcept
          -> std::coroutine_handle<> {
        const std::coroutine_handle<> continuation = handle.promise().Continuation();
        return continuation != nullptr ? continuation : std::noop_coroutine();
      }

      void await_resume() const noexcept {}
    };

    [[nodiscard]] auto get_return_object() noexcept -> Task {
      return Task{Handle::from_promise(*this)};
    }

    [[nodiscard]] auto initial_suspend() const noexcept -> std::suspend_always {
      return {};
    }

    [[nodiscard]] auto final_suspend() const noexcept -> FinalAwaiter {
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

  Task(Task&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}

  Task& operator=(Task&& other) noexcept {
    if (this != &other) {
      Destroy();
      handle_ = std::exchange(other.handle_, nullptr);
    }
    return *this;
  }

  ~Task() {
    Destroy();
  }

  [[nodiscard]] auto Done() const noexcept -> bool {
    return handle_ == nullptr || handle_.done();
  }

  [[nodiscard]] auto GetHandle() const noexcept -> Handle {
    return handle_;
  }

  [[nodiscard]] auto ReleaseHandle() noexcept -> Handle {
    return std::exchange(handle_, nullptr);
  }

  auto operator co_await() && noexcept -> Awaiter {
    return Awaiter{ReleaseHandle()};
  }

 private:
  void Destroy() noexcept {
    if (handle_ != nullptr) {
      handle_.destroy();
      handle_ = nullptr;
    }
  }

  Handle handle_{};
};

}  // namespace lume
