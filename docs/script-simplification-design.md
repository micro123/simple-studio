# M11～M15 脚本简化设计

本文冻结 M11～M15 的设计基线。目标是减少应用开发者必须手工维护的描述符、属性同步、回调字符串和工程配置，同时保留普通程序与 GUI 程序共用同一脚本模型。本文是设计与评审产物，不代表实现已经完成。

## 范围与非目标

范围包括 Python、Lua、GUI 宿主和普通程序宿主中的脚本模型、动作、属性、集合、异步服务以及最小工程配置。现有 ScriptModuleDescriptor、ScriptPresentation、宿主权限、预算、取消令牌和桌面服务继续作为底层合同。

非目标包括重新实现脚本解释器、为 GUI 建立第二套状态系统、自动执行项目脚本进行设计预览、隐式开放普通方法、跨进程共享可变模型、删除显式发布配置，以及在 M11～M15 内增加计算属性的完整依赖推导系统。

## 核心决策

### 1. 一个模型，两类宿主

脚本模块导出一个 `Model` 实例工厂。GUI 宿主通过 `ScriptPresentation` 绑定模型，普通程序通过 `ScriptModel` 直接创建模型并订阅属性、动作和生命周期事件。两者共享描述符、属性写回、集合变更、取消和错误合同。GUI 绑定不是模型 API 的前提。

### 2. 描述符自动生成，显式声明保留为底层接口

Python 使用 `Model` 基类和 `@action`。类字段、类型注解和 `field()` 生成属性描述。只有 `@action`、生命周期方法和显式导出成员进入公开描述符。Lua 使用 `simple.model{}` 或 `simple.model{ properties=..., actions=... }`，普通函数不自动导出。现有 `descriptor` 仍可加载，迁移完成后只作为低层兼容输入，不继续扩展。

```python
from simple import Model, action

class Counter(Model):
    count: int = 0
    phase: str = "Starting"

    def on_start(self):
        self.after(600, self.ready)

    def ready(self):
        self.phase = "Ready"

    @action
    def increment(self):
        self.count += 1
```

```lua
local Counter = simple.model { count = 0, phase = "Starting" }
function Counter:on_start() self:after(600, self.ready) end
function Counter:ready() self.phase = "Ready" end
function Counter.actions:increment() self.count = self.count + 1 end
return Counter
```

### 3. 属性写回由模型代理完成

模型字段是代理值。赋值先经过一次边界类型校验，再发布变化。业务脚本不调用 `host.properties.set`。批量变更使用 `with self.update():` 或 Lua 的 `simple.batch(function() ... end)`，在一个事务中合并通知。内部回调仍可使用底层属性接口，避免重复校验。

### 4. 动作和生命周期保持明确

`@action` 与 `Model.actions` 是界面和普通程序都可以调用的公开动作。普通方法保持私有。`on_start`, `on_stop` 和取消规则沿用现有生命周期。动作调用返回结构化结果或抛出脚本错误。参数和结果从 Python 注解或 Lua 显式 schema 推导，无法安全推导时必须显式声明。

### 5. 普通程序使用同一模型入口

普通程序不需要 GUI、页面或 `ScriptPresentation`。公开 C++ 接口新增 `ScriptModel` 适配层，提供 `create`, `get`, `set`, `call`, `subscribe`, `run_until_idle` 和 `cancel`。Python/Lua 宿主服务通过同一 `ScriptModelContext` 注入。程序可以只加载模型和服务，不加载窗口资源。

### 6. 异步服务使用任务句柄

M13 提供 `after`, `every`, `files.open/save`, `windows.open/close`, `settings` 和普通程序可用的 `call_service`。异步调用返回可取消任务。关闭模型先取消任务，再发唯一完成结果。文件选择复用 Windows DesktopServices 及现有 Linux Portal，不在脚本层重新实现对话框。

### 7. 集合先做可观察增量更新，计算属性后置

M12 提供 `ObservableList` 的新增、删除、移动和批量更新。每个实例独立拥有集合。记录键必须显式指定或由稳定字段提供。计算属性只在 M15 设计保留依赖接口，在完成依赖跟踪前不承诺自动失效。

### 8. 三文件最小工程是 Studio 的默认体验

最小脚本工程使用 `app.json`, `Main.gui`, `model.py` 或 `model.lua`。语言从入口扩展名识别，默认组件为 `Main`，默认 Release，资源清单和预览数据由静态入口分析生成。分析禁止执行脚本。多窗口、混合工程、原生工程和显式发布配置继续使用完整配置。

## 分阶段交付

| 阶段 | 交付 | 主要验证 |
|---|---|---|
| M11 | Python `Model`、Lua `simple.model`、自动描述符、自动属性通知、动作声明 | Python/Lua 计数器、普通程序宿主、旧描述符回归 |
| M12 | 直接绑定、双向绑定、ObservableList、批量更新 | 账本集合增删改、键稳定、GUI 与普通程序订阅一致 |
| M13 | 定时器、文件、窗口、偏好和 C++ 服务任务 | 取消、关闭、文件选择成功/取消、服务错误 |
| M14 | 三文件工程、静态分析、模板和 Studio 事件生成 | 无脚本执行的创建、预览、源码跳转、迁移和发布 |
| M15 | 全量迁移与 Windows 交付验收 | 计数器、账本、混合波形、项目中心、安装包和普通程序样例 |

## 设计不变量

1. 模型描述符是唯一公开成员来源，GUI 和普通程序不会各自推导一份 schema。
2. 外部数据只在模型边界校验一次，内部状态通过类型化代理流转。
3. 公开动作必须可取消、可报告错误，关闭模型不会留下活动任务。
4. Studio 静态分析不会导入或执行项目脚本。
5. 集合更新以稳定键和增量事件为基础，不能因简写退化为无界全量刷新。
6. 旧 descriptor 输入在迁移期继续可读，新的脚手架和文档只生成简写形式。

## 评审状态

本设计经过 Dreamer、Realist、Critic 三个分离视角的本地只读评审，并完成一次校准。评审不是独立代理或独立人员执行，因此不称为多方评审。评审报告见 `docs/reviews/script-simplification-design-review.md`。
