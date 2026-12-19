// The engine state machine. This type is pure: it owns no threads, queues, or
// Tgfx objects. The render thread is its only writer; events it produces are
// published to the UI thread through the event ring.
export module lume.engine.state;

import std;

export namespace lume {

enum class EngineState : std::uint8_t {
  kCreated,
  kInitializing,
  kRunning,
  kSuspended,
  kStopping,
  kStopped,
  kFailed,
};

enum class EngineCommand : std::uint8_t {
  kStart,
  kSurfaceReady,
  kSuspend,
  kResume,
  kFrame,
  kResize,
  kStop,
  kFinish,
  kFault,
};

struct EngineTransition {
  bool accepted = false;
  EngineState from = EngineState::kCreated;
  EngineState to = EngineState::kCreated;
};

class EngineStateMachine {
 public:
  EngineStateMachine() = default;

  [[nodiscard]] auto State() const noexcept -> EngineState {
    return state_;
  }

  [[nodiscard]] auto IsTerminal() const noexcept -> bool {
    return state_ == EngineState::kStopped || state_ == EngineState::kFailed;
  }

  [[nodiscard]] auto CanAcceptFrames() const noexcept -> bool {
    return state_ == EngineState::kRunning;
  }

  [[nodiscard]] auto Handle(EngineCommand command) noexcept -> EngineTransition {
    const EngineState from = state_;
    EngineState to = from;
    bool accepted = false;

    switch (from) {
      case EngineState::kCreated:
        accepted = HandleCreated(command, &to);
        break;
      case EngineState::kInitializing:
        accepted = HandleInitializing(command, &to);
        break;
      case EngineState::kRunning:
        accepted = HandleRunning(command, &to);
        break;
      case EngineState::kSuspended:
        accepted = HandleSuspended(command, &to);
        break;
      case EngineState::kStopping:
        accepted = command == EngineCommand::kFinish;
        if (accepted) {
          to = EngineState::kStopped;
        }
        break;
      case EngineState::kStopped:
      case EngineState::kFailed:
        accepted = HandleTerminal(command, &to);
        break;
    }

    if (accepted) {
      state_ = to;
    }
    return EngineTransition{accepted, from, to};
  }

 private:
  [[nodiscard]] static auto HandleCreated(EngineCommand command, EngineState* next) noexcept
      -> bool {
    switch (command) {
      case EngineCommand::kStart:
        *next = EngineState::kInitializing;
        return true;
      case EngineCommand::kStop:
        *next = EngineState::kStopped;
        return true;
      default:
        return false;
    }
  }

  [[nodiscard]] static auto HandleInitializing(EngineCommand command, EngineState* next) noexcept
      -> bool {
    switch (command) {
      case EngineCommand::kSurfaceReady:
        *next = EngineState::kRunning;
        return true;
      case EngineCommand::kStop:
        *next = EngineState::kStopping;
        return true;
      case EngineCommand::kFault:
        *next = EngineState::kFailed;
        return true;
      default:
        return false;
    }
  }

  [[nodiscard]] static auto HandleRunning(EngineCommand command, EngineState* next) noexcept
      -> bool {
    switch (command) {
      case EngineCommand::kFrame:
      case EngineCommand::kResize:
        *next = EngineState::kRunning;
        return true;
      case EngineCommand::kSuspend:
        *next = EngineState::kSuspended;
        return true;
      case EngineCommand::kStop:
        *next = EngineState::kStopping;
        return true;
      case EngineCommand::kFault:
        *next = EngineState::kFailed;
        return true;
      default:
        return false;
    }
  }

  [[nodiscard]] static auto HandleSuspended(EngineCommand command, EngineState* next) noexcept
      -> bool {
    switch (command) {
      case EngineCommand::kResume:
        *next = EngineState::kRunning;
        return true;
      case EngineCommand::kResize:
        *next = EngineState::kSuspended;
        return true;
      case EngineCommand::kStop:
        *next = EngineState::kStopping;
        return true;
      default:
        return false;
    }
  }

  [[nodiscard]] auto HandleTerminal(EngineCommand command, EngineState* next) const noexcept
      -> bool {
    if (command == EngineCommand::kStop && state_ == EngineState::kFailed) {
      *next = EngineState::kStopped;
      return true;
    }
    return false;
  }

  EngineState state_ = EngineState::kCreated;
};

[[nodiscard]] constexpr auto EngineStateName(EngineState state) noexcept -> std::string_view {
  switch (state) {
    case EngineState::kCreated:
      return "created";
    case EngineState::kInitializing:
      return "initializing";
    case EngineState::kRunning:
      return "running";
    case EngineState::kSuspended:
      return "suspended";
    case EngineState::kStopping:
      return "stopping";
    case EngineState::kStopped:
      return "stopped";
    case EngineState::kFailed:
      return "failed";
  }
  return "unknown";
}

// Advances a non-terminal engine toward kStopped. Terminal states (kStopped and
// kFailed) are left untouched, and kStopping waits for FinishShutdown().
// kCreated stops in one step; kInitializing, kRunning, and kSuspended enter
// kStopping so the caller can release resources before finishing.
[[nodiscard]] auto BeginShutdown(EngineStateMachine& machine) noexcept -> EngineTransition {
  const EngineState state = machine.State();
  switch (state) {
    case EngineState::kCreated:
    case EngineState::kInitializing:
    case EngineState::kRunning:
    case EngineState::kSuspended:
      return machine.Handle(EngineCommand::kStop);
    case EngineState::kStopping:
    case EngineState::kStopped:
    case EngineState::kFailed:
      break;
  }
  return EngineTransition{false, state, state};
}

// Completes the shutdown started by BeginShutdown(). Only kStopping advances to
// kStopped; every other state is left unchanged.
[[nodiscard]] auto FinishShutdown(EngineStateMachine& machine) noexcept -> EngineTransition {
  const EngineState state = machine.State();
  if (state != EngineState::kStopping) {
    return EngineTransition{false, state, state};
  }
  return machine.Handle(EngineCommand::kFinish);
}

}  // namespace lume
