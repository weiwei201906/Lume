// Frame-driven animation controllers. Controllers are ticked once per frame by
// the UI loop; the math stays out of the coroutine hot path.
export module lume.animation;

import std;

export namespace lume {

enum class Curve : std::uint8_t {
  kLinear,
  kEaseOut,
};

class AnimationController {
 public:
  AnimationController(float from, float to, std::chrono::milliseconds duration,
                      Curve curve = Curve::kLinear);

  void Start();
  void Stop();

  // Returns true when the controller reached its end value.
  auto Advance(std::chrono::nanoseconds delta) -> bool;

  [[nodiscard]] auto Value() const noexcept -> float {
    return value_;
  }

  [[nodiscard]] auto IsRunning() const noexcept -> bool {
    return running_;
  }

  [[nodiscard]] auto IsFinished() const noexcept -> bool {
    return finished_;
  }

  void SetOnUpdate(std::function<void(float)> callback);
  void SetOnComplete(std::function<void()> callback);

 private:
  float from_;
  float to_;
  std::chrono::nanoseconds duration_;
  std::chrono::nanoseconds elapsed_{0};
  Curve curve_;
  float value_;
  bool running_ = false;
  bool finished_ = false;
  std::function<void(float)> on_update_;
  std::function<void()> on_complete_;
};

class AnimationScheduler {
 public:
  void Add(std::shared_ptr<AnimationController> controller);
  void Tick(std::chrono::nanoseconds delta);
  void Clear();

  [[nodiscard]] auto Size() const noexcept -> std::size_t {
    return controllers_.size();
  }

 private:
  std::vector<std::shared_ptr<AnimationController>> controllers_;
};

}  // namespace lume
