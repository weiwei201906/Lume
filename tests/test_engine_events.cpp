import std;
import lume;

namespace {

auto MakePointerEvent(lume::PointerAction action, float x, float y) -> lume::EngineEvent {
  lume::EngineEvent event;
  event.type = lume::EngineEventType::kPointer;
  event.pointer.action = action;
  event.pointer.x = x;
  event.pointer.y = y;
  return event;
}

auto MakeTypedEvent(lume::EngineEventType type) -> lume::EngineEvent {
  lume::EngineEvent event;
  event.type = type;
  return event;
}

auto TestControlsAreLossless() -> bool {
  // The ring capacity rounds up to a power of two.
  lume::EngineEventChannel channel(8, 4);
  const std::array<lume::EngineEventType, 6> expected = {
      lume::EngineEventType::kPointer, lume::EngineEventType::kKey,
      lume::EngineEventType::kResize,  lume::EngineEventType::kPointer,
      lume::EngineEventType::kError,   lume::EngineEventType::kStopped,
  };

  if (!channel.Push(MakePointerEvent(lume::PointerAction::kDown, 3.0F, 4.0F)) ||
      !channel.Push(MakeTypedEvent(lume::EngineEventType::kKey)) ||
      !channel.Push(MakeTypedEvent(lume::EngineEventType::kResize)) ||
      !channel.Push(MakePointerEvent(lume::PointerAction::kUp, 5.0F, 6.0F)) ||
      !channel.Push(MakeTypedEvent(lume::EngineEventType::kError)) ||
      !channel.Push(MakeTypedEvent(lume::EngineEventType::kStopped))) {
    return false;
  }

  for (const lume::EngineEventType type : expected) {
    lume::EngineEvent event;
    if (!channel.Pop(event) || event.type != type) {
      return false;
    }
  }
  lume::EngineEvent extra;
  return !channel.Pop(extra) && !channel.Overflowed() && channel.DroppedEvents() == 0;
}

auto TestMovesDoNotDisplaceControls() -> bool {
  lume::EngineEventChannel channel(2, 2);
  // Only two moves fit in the move ring; the third is dropped. The two control
  // events still fit in the control ring and are delivered in order.
  if (!channel.Push(MakePointerEvent(lume::PointerAction::kMove, 1.0F, 1.0F)) ||
      !channel.Push(MakePointerEvent(lume::PointerAction::kMove, 2.0F, 2.0F)) ||
      !channel.Push(MakePointerEvent(lume::PointerAction::kDown, 3.0F, 3.0F)) ||
      !channel.Push(MakePointerEvent(lume::PointerAction::kMove, 4.0F, 4.0F)) ||
      !channel.Push(MakePointerEvent(lume::PointerAction::kUp, 5.0F, 5.0F))) {
    return false;
  }
  if (channel.Overflowed() || channel.DroppedEvents() != 1) {
    return false;
  }

  std::array<lume::PointerAction, 4> actions{};
  for (lume::PointerAction& action : actions) {
    lume::EngineEvent event;
    if (!channel.Pop(event) || event.type != lume::EngineEventType::kPointer) {
      return false;
    }
    action = event.pointer.action;
  }
  return actions.at(0) == lume::PointerAction::kMove &&
         actions.at(1) == lume::PointerAction::kMove &&
         actions.at(2) == lume::PointerAction::kDown && actions.at(3) == lume::PointerAction::kUp;
}

auto TestControlOverflowPublishesError() -> bool {
  lume::EngineEventChannel channel(2, 2);
  if (!channel.Push(MakeTypedEvent(lume::EngineEventType::kResize)) ||
      !channel.Push(MakeTypedEvent(lume::EngineEventType::kKey))) {
    return false;
  }
  // The control ring is full: a control event must be reported to the producer,
  // never silently discarded.
  if (channel.Push(MakePointerEvent(lume::PointerAction::kDown, 0.0F, 0.0F))) {
    return false;
  }
  if (!channel.Overflowed()) {
    return false;
  }

  lume::EngineEvent event;
  if (!channel.Pop(event) || event.type != lume::EngineEventType::kResize) {
    return false;
  }
  if (!channel.Pop(event) || event.type != lume::EngineEventType::kKey) {
    return false;
  }
  if (!channel.Pop(event) || event.type != lume::EngineEventType::kError ||
      event.message != lume::EngineEventChannel::OverflowMessage()) {
    return false;
  }
  return !channel.Pop(event);
}

auto TestFramePresentedIsDroppable() -> bool {
  lume::EngineEventChannel channel(4, 2);
  if (!channel.Push(MakeTypedEvent(lume::EngineEventType::kResize)) ||
      !channel.Push(MakeTypedEvent(lume::EngineEventType::kKey))) {
    return false;
  }
  // Fill the droppable ring with moves; the following frame notice is dropped.
  if (!channel.Push(MakePointerEvent(lume::PointerAction::kMove, 1.0F, 1.0F)) ||
      !channel.Push(MakePointerEvent(lume::PointerAction::kMove, 2.0F, 2.0F))) {
    return false;
  }
  if (!channel.Push(MakeTypedEvent(lume::EngineEventType::kFramePresented))) {
    return false;
  }
  // A dropped advisory event must not fault the engine or block a control.
  if (!channel.Push(MakePointerEvent(lume::PointerAction::kDown, 0.0F, 0.0F)) ||
      channel.Overflowed() || channel.DroppedEvents() != 1) {
    return false;
  }

  lume::EngineEvent event;
  return channel.Pop(event) && event.type == lume::EngineEventType::kResize && channel.Pop(event) &&
         event.type == lume::EngineEventType::kKey && channel.Pop(event) &&
         event.type == lume::EngineEventType::kPointer && event.pointer.x == 1.0F &&
         channel.Pop(event) && event.type == lume::EngineEventType::kPointer &&
         event.pointer.x == 2.0F && channel.Pop(event) &&
         event.pointer.action == lume::PointerAction::kDown && !channel.Pop(event);
}

auto TestFramePresentedIsDeliveredWhenSpaceRemains() -> bool {
  lume::EngineEventChannel channel(4, 4);
  if (!channel.Push(MakeTypedEvent(lume::EngineEventType::kFramePresented))) {
    return false;
  }
  lume::EngineEvent event;
  return channel.Pop(event) && event.type == lume::EngineEventType::kFramePresented &&
         !channel.Pop(event) && channel.DroppedEvents() == 0;
}

auto TestMovesMergeInProductionOrder() -> bool {
  lume::EngineEventChannel channel(8, 8);
  if (!channel.Push(MakePointerEvent(lume::PointerAction::kMove, 1.0F, 1.0F)) ||
      !channel.Push(MakeTypedEvent(lume::EngineEventType::kResize)) ||
      !channel.Push(MakePointerEvent(lume::PointerAction::kMove, 2.0F, 2.0F)) ||
      !channel.Push(MakeTypedEvent(lume::EngineEventType::kKey)) ||
      !channel.Push(MakePointerEvent(lume::PointerAction::kMove, 3.0F, 3.0F))) {
    return false;
  }

  lume::EngineEvent event;
  if (!channel.Pop(event) || event.type != lume::EngineEventType::kPointer ||
      event.pointer.x != 1.0F) {
    return false;
  }
  if (!channel.Pop(event) || event.type != lume::EngineEventType::kResize) {
    return false;
  }
  if (!channel.Pop(event) || event.type != lume::EngineEventType::kPointer ||
      event.pointer.x != 2.0F) {
    return false;
  }
  if (!channel.Pop(event) || event.type != lume::EngineEventType::kKey) {
    return false;
  }
  return channel.Pop(event) && event.type == lume::EngineEventType::kPointer &&
         event.pointer.x == 3.0F && !channel.Pop(event);
}

}  // namespace

auto main() -> int {
  if (!TestControlsAreLossless() || !TestMovesDoNotDisplaceControls() ||
      !TestControlOverflowPublishesError() || !TestFramePresentedIsDroppable() ||
      !TestFramePresentedIsDeliveredWhenSpaceRemains() || !TestMovesMergeInProductionOrder()) {
    return 1;
  }

  std::println("test_engine_events: ok");
  return 0;
}
