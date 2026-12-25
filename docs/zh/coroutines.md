# 协程

Lume 协程用于表达跨帧的序列。`Task<T>`、`CoroutineScheduler` 和内置等待器（awaiter）仅限 UI 线程使用；本页定义它们的契约，[architecture.md](./architecture.md#12-coroutines-and-animation-lifetime) 概述了不变量。

## 模型与边界 {#model-and-boundaries}

将协程用于随时间线性排列的流程：动画、手势序列、过渡和加载链。协程是控制流工具，不是渲染或事件机制。

- **在 UI 线程上运行**，位于帧流水线的 `Resume` 阶段：先 `AnimationScheduler::Tick`，再 `CoroutineScheduler::BeginFrame(timestamp)` 和 `RunReady(256)`，然后 `WidgetTree::Build`、采样、布局和绘制。
- **可以**更新应用状态、调用 `SetState` 或标记组件为脏、启动或停止控制器、调度其他任务，并在帧、定时器或动画上挂起。
- **不得**调用布局、绘制或构建；接触 Tgfx；阻塞于互斥锁、条件变量、I/O 或 `std::this_thread::sleep_for`；或假设会在挂起的同一帧恢复。
- 调度器**不是线程安全的**。恢复一个协程可能调度另一个协程；新调度的协程若预算允许，会在同一次 `RunReady` 排空中运行。
- 不要将协程用于逐指针移动处理、逐节点布局或绘制、渲染线程，或没有挂起的固定频率工作（请使用 `AnimationController`）。

::: warning 协程不得阻塞或触碰引擎内部
协程在 UI 线程的 `Resume` 阶段运行，**不得**调用布局、绘制或构建，不得接触 Tgfx，也不得阻塞于互斥锁、条件变量、I/O 或 `std::this_thread::sleep_for`。调度器**不是线程安全的**；协程可能不会在挂起的同一帧恢复。需要固定帧率且无挂起的工作请使用 `AnimationController`。
:::

`Application::Schedule(Task<void>)` 转发到应用的调度器；`Application::AddAnimation` 添加一个控制器。测试可以直接创建 `CoroutineScheduler` 并调用 `BeginFrame`/`RunReady`。

## `Task<T>` {#task-t}

`Task<T>` 是惰性的且仅可移动。创建它会分配一个帧，但在首次恢复（被等待或被调度）之前不会运行任何用户代码。等待使用**对称转移**，因此嵌套等待不会增长 C++ 栈。恰好一个 `Task` 拥有其帧。默认构造的 `Task` 没有帧；等待它会立即以 `T{}` 完成。`Task<void>` 是特化。

- **不能抛出异常**：`unhandled_exception()` 调用 `std::terminate()`。请通过任务值返回状态或错误值；没有内置的 `Result<T>`。
- **没有取消令牌**：销毁任务或调度器即取消（见[生命周期与取消](#lifetime-and-cancellation)）。
- `Schedule` 只接受 `Task<void>`；请把有返回值的任务包装进一个等待它的 `Task<void>`。

契约违规在调试和发布构建中都会 fail closed，采用确定性回退并计数，而不是挂起或中止：

| 情况 | 计数器 | 结果 |
| --- | --- | --- |
| 默认构造的 `Task` | 无 | 立即 `T{}` / 完成 |
| 已移动、已释放或已消费的 `Task`；已移动的等待器；完成前调用 `await_resume` | `PromiseBase::AwaitViolations()` 递增（线程局部） | `T{}` / 立即完成 |

默认构造的 `Task` 首次等待不计入；该次等待后它已处于被移动状态，因此第二次等待会计数。此计数器与 `ResumeViolations()` 都属于**发布构建（NDEBUG）契约**：契约违规绝不会静默挂起或中止。

::: warning 契约违约（Debug 与 Release 一致）
`Task` **不能抛出异常**：`unhandled_exception()` 会调用 `std::terminate()`。默认构造的 `Task` 首次等待返回 `T{}` 且不计数，第二次等待则计入 `PromiseBase::AwaitViolations()`。这些回退以及 `ResumeViolations()` 是**发布构建（NDEBUG）契约**：违约时确定性回退并计数，不会静默挂起或中止。
:::

## 生命周期与取消 {#lifetime-and-cancellation}

1. 既未被等待也未被调度的 `Task`，在其 `Task` 被销毁时销毁帧。
2. 等待会使子帧保持存活直到 await 表达式结束；子任务记录其父 promise。
3. `Schedule` 将帧转移给调度器；协程完成时调度器销毁已分离的根。已分离的根拥有其 await 链，恢复子任务会沿链进行。
4. 已分离的任务必须能在**任意挂起点**安全销毁：按值或 `weak_ptr` 捕获，绝不按引用捕获临时对象或作用域可能先结束的栈对象。
5. 销毁待处理任务会取消它：帧析构函数运行并释放捕获。除非你编写了析构函数或作用域守卫，否则不会运行用户清理代码。
6. 销毁 `CoroutineScheduler` 会使其**生命周期令牌**过期，分离外部等待者（例如动画等待者），然后销毁待处理的已分离根。保留的 `AnimationController` 在恢复等待者之前会检查弱令牌。
7. 销毁 `AnimationController` 会取消停靠在它上面的等待者。销毁 `AnimationScheduler` 或调用 `AnimationScheduler::Clear()` 会停止所有保留的控制器并唤醒其等待者；取消时不会运行完成回调。

**没有面向用户的取消令牌**，也没有移除某个已调度任务的 API；已调度的分离任务归调度器所有，直到完成或调度器被销毁。

::: tip 分离任务的捕获规则
已分离的任务可能在**任意挂起点**被销毁，因此必须按值或 `weak_ptr` 捕获，**绝不能**按引用捕获临时对象或栈对象。销毁待处理任务只会运行帧析构函数并释放捕获；除非你编写了析构函数或作用域守卫，否则不会执行用户清理代码。
:::

## 调度器 {#scheduler}

`CoroutineScheduler` 是侵入式的且单线程。`SchedulerNode` 位于 promise 中，因此入队不分配内存。

| 结构 | 行为 |
| --- | --- |
| 就绪队列 | 侵入式 FIFO；`Schedule` 和唤醒负责入队，`RunReady` 负责弹出 |
| 帧等待者 | 侵入式链表；`NextFrame` 停靠于此，`BeginFrame` 将所有等待者移入就绪 |
| 定时器堆 | 以截止时间、再以序号排序的最小堆；`BeginFrame` 将 `deadline <= timestamp` 的定时器移入就绪 |
| 外部等待者 | 供动画等非调度器 awaitable 使用的侵入式链表；所有者调用 `Resume`；调度器拆除时运行每个所有者的清理钩子 |

`BeginFrame(timestamp)` 递增 `frame_number`，设置 `timestamp` 和 `delta`（首帧为零），并将帧等待者和过期定时器移入就绪。`RunReady(budget)` 最多恢复 `budget` 个就绪协程并返回数量。`Application` 调用 `RunReady(256)`；剩余的已就绪协程等待下一帧，因此自我重调度的协程无法饿死布局和绘制。

`Resume(promise)` 唤醒外部等待者或显式跟踪的等待者：

| 节点状态或调用 | 效果 |
| --- | --- |
| `kExternal` | 从外部链表解除链接并入队就绪 |
| `kReady` | 合并；不产生重复队列项，不计违规 |
| `kNone` | 入队就绪（显式唤醒合法） |
| `kFrame` 或 `kTimer` | **拒绝**：`ResumeViolations()` 递增；节点留在原链表中，仍会在其帧或定时器时刻唤醒 |
| 空句柄或所有者 | **拒绝**并计数；不排入任何内容 |
| 在另一个调度器运行 `RunReady` 时调用 | **拒绝**并计数；等待链表保持不变 |

`ResumeViolations()` 按调度器累计。合法的外部、就绪和 none 恢复不受影响；对于这些状态，在任何 `RunReady` 之外调用 `Resume` 都是合法的。`CoroutineScheduler::Current()`、`Timing()` 和 `Lifetime()` 分别暴露正在运行的调度器、当前时序和存活令牌。

**等待注册在所有构建中 fail closed。** `NextFrame()`/`Sleep()`/外部等待者通过 `AddFrameWaiter`、`AddTimer`、`AddExternalWaiter` 注册 `SchedulerNode`；它们只接受非空句柄且节点处于 `WaitState::kNone`。空句柄或已在任何列表中排队/停靠的节点会被拒绝并计入 **`CoroutineScheduler::WaiterViolations()`**，且不改动任何列表、节点状态或注册字段；原有注册仍按正常路径唤醒。有效注册从不递增该计数。此契约在 release 与 debug 构建中都成立，与 `ResumeViolations()` 分开。

## 等待器 {#awaiters}

| 等待器 | 契约 |
| --- | --- |
| `NextFrame()` | 挂起到下一帧开始，并返回新的 `FrameTiming{frame_number, timestamp, delta}`；绝不会两次返回同一帧。 |
| `Sleep(duration)` | 挂起到首个时间戳不早于“上一帧时间戳 + `duration`”的 `BeginFrame` 为止；`duration <= 0` 为空操作。它不会唤醒 UI 线程；恢复遵循帧节拍。 |
| `controller.Wait()` | 停靠在 `AnimationController` 上，在它完成或被取消时恢复。不返回值：await 之后读取 `Value()` 和 `IsCancelled()`。已处于终态的控制器会立即完成。 |

`NextFrame` 和 `Sleep` 需要当前的 `CoroutineScheduler`，没有调度器运行时会断言。

`Wait()` 在当前 `CoroutineScheduler` 中注册外部等待者，并通过 `Resume` 恢复；没有当前调度器时它会立即继续而不是停靠（调试构建中断言）。等待期间要让控制器保持存活。`AnimationScheduler::Add` 启动控制器，`Application::AddAnimation` 转发给它。`Stop` 取消一次运行、唤醒等待者并跳过 `on_complete`。

**已计划、尚未实现：** 信号等待者（`Wait(Signal<T>&)`）、手势等待器（`NextGestureEvent(GestureArena&)`）、`WhenAll`/`WhenAny` 和取消 API。运行时仅提供 `NextFrame`、`Sleep` 和 `AnimationController::Wait`。

::: info 当前可用的等待器
运行时只提供 `NextFrame`、`Sleep` 和 `AnimationController::Wait`。信号等待者（`Wait(Signal<T>&)`）、手势等待器（`NextGestureEvent(GestureArena&)`）、`WhenAll`/`WhenAny` 以及取消 API **已计划但尚未实现**。
:::

## 动画控制器与协程的取舍 {#animation-controllers-versus-coroutines}

`AnimationController` 保存逐帧计算；`AnimationScheduler` 对保留的控制器执行 tick，并在 tick 结束时移除已完成或已取消的控制器。`Tick(delta)` 在至少一个运行中的控制器推进时返回 true。`Start` 从终态开始新一轮运行；`Stop` 是终态取消（完成后为空操作）；`Advance` 在完成或取消时返回 true；`Value()`、`IsRunning()`、`IsFinished()` 和 `IsCancelled()` 报告状态。`SetOnUpdate` 和 `SetOnComplete` 回调会被快照，因此它们可以安全地替换自身或调用 `Stop`/`Clear`。没有公开的 `Ticker`；只有当非动画的逐帧工作需要时，才添加通用 ticker。

| 工作 | 使用方式 |
| --- | --- |
| 200 ms 内每帧改变不透明度 | 由 `AnimationScheduler` 驱动 tick 的 `AnimationController`；每帧无需恢复协程 |
| 依次运行动画 A、B、C | 协程依次等待各控制器：总共三次恢复 |
| 等待字体或图像，然后重建 | 协程等待信号（计划中） |
| 跟踪指针移动 | 识别器状态机；每个事件不启动协程 |
| 长按、拖动、然后甩动 | 识别器状态机，加上一个负责应用流程的协程 |
| 对文本字段去抖 | `Sleep` 加一个协程 |

## 帧顺序 {#frame-ordering}

对于在第 N 帧运行的协程：

- `co_await NextFrame()` 最早在第 **N+1** 帧恢复。
- 在 `Resume` 期间启动的动画首次在 **N+1** 帧 tick，因为 `AnimationScheduler::Tick` 在 `Resume` 之前运行。
- 在 `Tick` 期间完成的动画会及时唤醒其等待者，以便参加同一帧的 `RunReady`。
- 在 `Resume` 期间进行的 `SetState` 和脏标记会纳入第 N 帧的 `WidgetTree::Build`，位于场景采样之前。
- `Application::Stop()` 在当前帧提交后生效；关闭路径不会重入地运行用户代码。

## 分配与测试 {#allocation-and-tests}

任务的帧只分配一次，来自**线程局部的尺寸类池**（64、128、256 和 512 字节；更大的帧使用全局分配器），并在删除时复用；线程退出时销毁池。帧不得比 UI 线程存活更久。调度和恢复不分配内存：就绪链接位于 promise 中，帧、定时器和外部等待者节点都是侵入式的。添加定时器时定时器堆的 vector 可能增长，添加等待者时 `AnimationController` 的等待者链表可能增长。

- `tests/test_task.cpp` 覆盖默认、已移动、已释放和已消费的等待，以及 `PromiseBase::AwaitViolations()`。
- `tests/test_coroutine.cpp` 覆盖嵌套任务、`NextFrame`/`Sleep`、外部与未注册的恢复，以及每条被拒绝的恢复路径和 `ResumeViolations()`。
- `tests/test_animation.cpp`、`tests/test_animation_callbacks.cpp` 和 `tests/test_animation_lifetime.cpp` 覆盖序列、重启、多等待者、`Stop`/`Clear`、重入回调、控制器销毁和调度器拆除。
- `tests/test_bench_coroutine.cpp` 检查热路径恢复的零分配和恢复的发布时序预算。

## 反模式 {#anti-patterns}

```cpp
// 错误：每帧一次协程恢复和一次分配。
Task<void> Animate() {
  for (int i = 0; i < 60; ++i) {
    co_await NextFrame();
    SetOpacity(i / 60.0F);
  }
}
```

改用由 `AnimationScheduler` 驱动 tick 的 `AnimationController`。不要在协程内用 `std::this_thread::sleep_for` 阻塞；应使用 `Sleep`。已分离的任务必须按值或 `shared_ptr` 捕获，绝不能捕获栈引用。渲染线程上的回调必须投递事件，而不能直接操作组件。
