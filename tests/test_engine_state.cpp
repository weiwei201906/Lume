import std;
import lume;

namespace {

auto Expect(lume::EngineStateMachine& machine, lume::EngineCommand command, bool accepted,
            lume::EngineState expected) -> bool {
  const lume::EngineTransition transition = machine.Handle(command);
  return transition.accepted == accepted && machine.State() == expected;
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

  std::println("test_engine_state: ok");
  return 0;
}
