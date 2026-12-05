// Application entry point: owns the UI loop and the render thread.
export module lume.app;

import std;
import lume.animation;
import lume.config;
import lume.engine.render;
import lume.foundation.scheduler;
import lume.foundation.task;
import lume.render;
import lume.widget;

export namespace lume {

class Application {
 public:
  explicit Application(std::shared_ptr<const Config> config = nullptr);
  ~Application();

  Application(const Application&) = delete;
  Application& operator=(const Application&) = delete;

  // Runs the UI loop until the native window closes. Must be called on the
  // thread that will own the widget tree.
  auto Run(std::shared_ptr<Widget> root) -> int;

  void AddAnimation(std::shared_ptr<AnimationController> controller);
  void Schedule(Task<void> task);
  void Stop();

 private:
  std::shared_ptr<const Config> config_;
  AnimationScheduler animations_;
  CoroutineScheduler coroutines_;
  std::atomic<bool> stop_{false};
  bool running_ = false;
};

}  // namespace lume
