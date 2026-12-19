import std;
import lume;

namespace {

auto Expect(lume::EngineStateMachine& machine, lume::EngineCommand command, bool accepted,
            lume::EngineState expected) -> bool {
  const lume::EngineTransition transition = machine.Handle(command);
  return transition.accepted == accepted && machine.State() == expected;
}

auto ReachState(lume::EngineStateMachine& machine, lume::EngineState target) -> bool {
  if (target == lume::EngineState::kCreated) {
    return machine.State() == target;
  }
  if (!Expect(machine, lume::EngineCommand::kStart, true, lume::EngineState::kInitializing)) {
    return false;
  }
  if (target == lume::EngineState::kInitializing) {
    return true;
  }
  if (target == lume::EngineState::kFailed) {
    return Expect(machine, lume::EngineCommand::kFault, true, lume::EngineState::kFailed);
  }
  if (!Expect(machine, lume::EngineCommand::kSurfaceReady, true, lume::EngineState::kRunning)) {
    return false;
  }
  if (target == lume::EngineState::kRunning) {
    return true;
  }
  if (target == lume::EngineState::kSuspended) {
    return Expect(machine, lume::EngineCommand::kSuspend, true, lume::EngineState::kSuspended);
  }
  if (!Expect(machine, lume::EngineCommand::kStop, true, lume::EngineState::kStopping)) {
    return false;
  }
  if (target == lume::EngineState::kStopping) {
    return true;
  }
  if (target == lume::EngineState::kStopped) {
    return Expect(machine, lume::EngineCommand::kFinish, true, lume::EngineState::kStopped);
  }
  return false;
}

auto TestShutdownFrom(lume::EngineState start, lume::EngineState after_begin,
                      lume::EngineState after_finish) -> bool {
  lume::EngineStateMachine machine;
  if (!ReachState(machine, start)) {
    return false;
  }
  if (start != lume::EngineState::kStopping) {
    // FinishShutdown() only completes a shutdown that BeginShutdown() started.
    const lume::EngineTransition premature = lume::FinishShutdown(machine);
    if (premature.accepted || premature.from != start || premature.to != start ||
        machine.State() != start) {
      return false;
    }
  }
  const lume::EngineTransition begin = lume::BeginShutdown(machine);
  if (begin.accepted != (after_begin != start) || begin.from != start || begin.to != after_begin ||
      machine.State() != after_begin) {
    return false;
  }
  const lume::EngineTransition finish = lume::FinishShutdown(machine);
  if (finish.accepted != (after_finish != after_begin) || finish.from != after_begin ||
      finish.to != after_finish || machine.State() != after_finish) {
    return false;
  }
  // Repeating shutdown on the final state must not move it again.
  const lume::EngineTransition repeated_begin = lume::BeginShutdown(machine);
  const lume::EngineTransition repeated_finish = lume::FinishShutdown(machine);
  return !repeated_begin.accepted && !repeated_finish.accepted &&
         repeated_begin.from == after_finish && repeated_begin.to == after_finish &&
         repeated_finish.from == after_finish && repeated_finish.to == after_finish &&
         machine.State() == after_finish;
}

}  // namespace

auto main() -> int {
  lume::EngineStateMachine machine;
  if (!Expect(machine, lume::EngineCommand::kFrame, false, lume::EngineState::kCreated)) {
    return 1;
  }
  if (!Expect(machine, lume::EngineCommand::kStart, true, lume::EngineState::kInitializing)) {
    return 1;
  }
  if (!Expect(machine, lume::EngineCommand::kStart, false, lume::EngineState::kInitializing)) {
    return 1;
  }
  if (!Expect(machine, lume::EngineCommand::kSurfaceReady, true, lume::EngineState::kRunning)) {
    return 1;
  }
  if (!machine.CanAcceptFrames()) {
    return 1;
  }
  if (!Expect(machine, lume::EngineCommand::kFrame, true, lume::EngineState::kRunning)) {
    return 1;
  }
  if (!Expect(machine, lume::EngineCommand::kSuspend, true, lume::EngineState::kSuspended)) {
    return 1;
  }
  if (!Expect(machine, lume::EngineCommand::kFrame, false, lume::EngineState::kSuspended)) {
    return 1;
  }
  if (!Expect(machine, lume::EngineCommand::kResume, true, lume::EngineState::kRunning)) {
    return 1;
  }
  if (!Expect(machine, lume::EngineCommand::kStop, true, lume::EngineState::kStopping)) {
    return 1;
  }
  if (!Expect(machine, lume::EngineCommand::kFrame, false, lume::EngineState::kStopping)) {
    return 1;
  }
  if (!Expect(machine, lume::EngineCommand::kFinish, true, lume::EngineState::kStopped)) {
    return 1;
  }

  lume::EngineStateMachine failed;
  if (!Expect(failed, lume::EngineCommand::kStart, true, lume::EngineState::kInitializing)) {
    return 1;
  }
  if (!Expect(failed, lume::EngineCommand::kFault, true, lume::EngineState::kFailed)) {
    return 1;
  }
  if (!Expect(failed, lume::EngineCommand::kStop, true, lume::EngineState::kStopped)) {
    return 1;
  }
  if (!failed.IsTerminal()) {
    return 1;
  }

  if (!TestShutdownFrom(lume::EngineState::kCreated, lume::EngineState::kStopped,
                        lume::EngineState::kStopped) ||
      !TestShutdownFrom(lume::EngineState::kInitializing, lume::EngineState::kStopping,
                        lume::EngineState::kStopped) ||
      !TestShutdownFrom(lume::EngineState::kRunning, lume::EngineState::kStopping,
                        lume::EngineState::kStopped) ||
      !TestShutdownFrom(lume::EngineState::kSuspended, lume::EngineState::kStopping,
                        lume::EngineState::kStopped) ||
      !TestShutdownFrom(lume::EngineState::kStopping, lume::EngineState::kStopping,
                        lume::EngineState::kStopped) ||
      !TestShutdownFrom(lume::EngineState::kStopped, lume::EngineState::kStopped,
                        lume::EngineState::kStopped) ||
      !TestShutdownFrom(lume::EngineState::kFailed, lume::EngineState::kFailed,
                        lume::EngineState::kFailed)) {
    return 1;
  }

  std::println("test_engine_state: ok");
  return 0;
}
