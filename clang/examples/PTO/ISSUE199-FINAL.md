# Issue #199 最终交付件
## C++ 前端接入现有 Davinci A5 IR 的技术可行性调研与原型验证

- 对应任务：[LinxISA/llvm-project#199](https://github.com/LinxISA/llvm-project/issues/199)（提出人 mouliangyu）
- 后续演进 issue：[LinxISA/llvm-project#229](https://github.com/LinxISA/llvm-project/issues/229)
- #199 最终交付评论：[issuecomment-7772914398](https://github.com/LinxISA/llvm-project/issues/199#issuecomment-7772914398)
- 调研与验证基线：PTOAS `master` 只读快照（`research/PTOAS-master/`，上游 GitCode `cann/pto-as`）+ `ptoas 0.79` release wheel；目标架构 Davinci A5
- 原型代码：[StewartXiang/llvm-project / pto-199-ast / clang/examples/PTO](https://github.com/StewartXiang/llvm-project/tree/pto-199-ast/clang/examples/PTO)（v0.4.1；本地代码提交 `1e9c92d`，push 后对应远端 `0827b9b1c7709cf326b219ecdab275c47b8d4665`）
- 说明：按 #199 原文，**原型不是必交付项**。本原型是调研过程中为验证「C++ → AST → PTO IR → A5 后端」而补充的最小实验实现，作为可行性证据，不应当作 production-grade C++ 编译器。

---

## 0. 摘要与结论

### 0.1 结论

**有条件可行（Conditionally Feasible）。**

技术上可以把 C++ 源码映射到 PTOAS 现有的 Davinci A5 tile 级 PTO IR，并完全复用 PTOAS 后续的布局推断、内存规划、同步插入、tile 融合/展开和 EmitC / VPTO 代码生成。推荐路线是 **A：Clang AST 级直译**（作为 out-of-tree Clang plugin 在模板实例化后的 AST 上识别 tile 库类型/调用并发射 `func/arith/scf + pto.*`），而不是先做通用 C++ lowering 再恢复 tile 语义。

成立前提是接受三条实测硬约束，并收窄语言/操作范围：

| 约束 | 内容 | 实测证据 |
|---|---|---|
| C1 | A5 VPTO 路径要求 tile 是函数局部的（`alloc_tile`/`subview`/`treshape`/`fusion_region` 产生），跨函数 tile 参数/返回值/`alwaysinline` 未被接受 | `evidence/ex2*`、`ex2_vpto_error.log`；原型在 helper 中内联展开 |
| C2 | A5 MAT load 要求合法视图/布局（矩阵乘需 5 维视图 + 指定 `blayout/slayout`），A3 的 2D 写法被 A5 TileLib 拒绝 | `evidence/ex3_a5_matmul.pto`、`mma2d_a5_vpto_error.log` |
| C3 | A5 tile 物理形状必须编译期确定；只有有效区（`valid`）可为动态；cube 路径默认 bridge，vector 路径走 VPTO/VMI | `PTOTypeDefs.td`、`04-C++面-to-PTOIR映射表.md`、softmax 原型实测 |

### 0.2 交付件与原文要求对应

| #199 要求 | 本交付件章节 | 状态 |
|---|---|---|
| 问题1：参考项目与技术路径比较 | §2 | 已调研核实（外部项目细节见 `01-调研报告.md` §2，有未核实项清单） |
| 问题2：Tile 编程 C++ 特性与工作量 | §3 | 已调研 + 33 项语义矩阵状态已归档 |
| 问题3：成对 C++ ↔ Davinci A5 IR 映射（核心） | §4 | 已给出手写 IR 实测与原型自动生成 IR 两类证据 |
| 交付4：集成边界、缺口、技术风险和成本 | §5 | 已更新原型新事实 |
| 交付5：结论、首批范围和分阶段建议 | §6 | 有条件可行；P0 原型超出原定必交付范围，P1+ 见 #229 |
| 开发与验证结果 | §7 | 原型 v0.4.1、75 前端 unittest、分层验证与未完成项 |
| 架构演进审视 | §8 | 结论：当前受限子集可持续演进；进入视图/动态有效区/多缓冲/一般控制流前需 0.5 架构前置，已建 #229 |
| 证据、复现与发布记录 | §9–§10 | 见文末 |

### 0.3 验证状态一句话

- **前端/IR 结构**：v0.4.1 干净源码重新构建，CTest `frontend`（75 unittest）+ `driver` 全部通过，日志 `packages/041-final-tests.log`。
- **PTOAS A5 文本路径**：0.3.x/0.4.0 阶段 18/21/22 个正例通过 EmitC + VPTO 文本生成；8 个早期多语义 fixture 也实测通过双后端文本生成。
- **A5 真机数值/保护区**：此前通过 `residual` 11/11（高度 0,1,15,16,17,19,31,32,33,64,65）、`softmax` 3/3（blocks 0/1/3）以及更早 38 项 P0 验证；**新增多语义 fixture 的 A5 复验未完成**（设备机 `pto238` 网络不可达，见 §7.4），不能称为已完成 A5 端到端验证。

---

## 1. 基线：PTOAS 现有 Davinci A5 IR 与编译路径

- **两层 IR**：上层为 tile 级 PTO IR（`!pto.tile_buf<...>`、`!pto.tensor_view<...>`、`!pto.partition_tensor_view<...>`、`!pto.ptr<...>` 以及 `pto.t*`、`arith`、`scf`）；下层为 VMI/VPTO 向量微码或 A5 cube bridge/fatobj。C++ 前端只负责上层 tile 级 PTO IR，不生成下层微码。
- **规模**：PTOAS `master` 快照中类型定义约 21 个 PTO 类型 + 2 个 VMI 类型；241 个 PTO op、127 个 VMI op、291 个 VPTO op、118 个 pass。
- **两条 A5 后端**：`--pto-backend=emitc` 生成调用 pto-isa 的 C++（实测会自动插入 `set_flag/wait_flag`）；`--pto-backend=vpto` 生成 VPTO/VMI 微码并可由 BiSheng 编译成设备目标。
- **六组手写 `.pto` 基线实验**（全部记录在 `evidence/`）：
  1. `vec_add.pto` → EmitC、VPTO 都通过（VPTO 出现 64 lane 循环 + 谓词 mask）。
  2. `ex1_runtime_loop.pto`（运行时 `scf.for` + 动态 offset）→ 两条路径通过。
  3. `ex2_helper.pto`（tile 返回值跨函数）→ EmitC 通过、VPTO 失败（`FoldTileBufIntrinsics`）。
  4. `ex2b_helper_into.pto`（tile out-param 跨函数）→ VPTO 失败。
  5. `ex2c_inline_attr.pto`（加 `alwaysinline`）→ VPTO 仍失败（流水线未消费该属性）。
  6. `ex3_a5_matmul.pto`（A5 5D 视图 matmul）→ VPTO 通过（得到 `mad_raw` / DMA 微码）；A3 2D 写法 `tmatmulk.pto` 报 `NoMatchingTemplate`。
- **基线结论**：后端已经承担布局、内存、同步、融合、调度；C++ 前端只需要产出正确的 tile 级结构化 IR，且必须在 tile 语义尚未被摊平时完成这步映射。

证据入口：`01-调研报告.md` §1、`02-证据索引.md`、`evidence/`、`research/PTOAS-master/`。

---

## 2. 问题1：参考项目与技术路径比较

详见 `01-调研报告.md` §2 及 `research/sub-cuda-tile-cpp.md`、`sub-polygeist-clangir.md`、`sub-tileop-bench.md`、`03-issue评论-路线选型.md`。核心比较：

| 候选路径 | 做法/代表 | 语义保留 | 开发量 | 长期维护与工具链成本 | 结论 |
|---|---|---|---|---|---|
| **A. AST 级直译** | Clang plugin（CUDA Tile C++ 式）：在实例化后的 AST 上识别 tile 类型/调用，直接产出 PTO IR | **高**（类型、编译期常量、对象身份/作用域、结构化控制流都在 AST） | 中（AI Agent 辅助：首批约 3–6 周；纯人工原估 3–4 人月） | 中（跟 LLVM/Clang API 与 PTOAS op 表；plugin 形态避免 fork） | **推荐** |
| B. 经保留 tile 语义的中间层 | 先出 CUDA Tile IR 再 importer → PTO IR | 中：Tile IR 没有 PTO 的 layout/valid_shape 等价概念 | 中高（额外 importer 与补语义） | 高（依赖外部版本节奏，语义落差） | 可做技术验证，不作产品路线 |
| C. 通用 C++ lowering 后恢复 | Polygeist 风格先到 memref+scf 再模式匹配 tile | **低**：地址空间/buffer 已在普通 lowering 中丢失布局、有效形状和对象身份 | 高（恢复规则不可靠） | 高（已停更于 2024-08，绑 Clang 私有 API，需向前移植） | 排除 |
| C'. CIR 直译 | 读 ClangIR 再转 PTO | 中：C++ 语义丰富，但无 memref/tile 模型，仍需自建 loc/layout/valid | 高 | 高：CIR 仍实验性且与 PTOAS 的 LLVM19 分支不一致 | 暂不推荐 |
| D. 语言级扩展 | 给 C++ 加 pragma/builtin 直接 lower 到 tile（`#pragma pto` 式） | 高 | 高（改 Clang + 新 builtin） | 高（fork 维护） | 长期方向，不作首批 |

其他调研结论：
- **CUDA Tile C++**（CUDA 13.3）：官方支持 C++ tile 前端，以 `cuda::tiles` + `nvcc --enable-tile` + Tile IR 为路径；但 Tile IR 的 tile 没有 PTO 的 layout/valid_shape，不能直接作为 PTO 语义中继；参考其「库类型 + 编译器识别 + 专用 IR」模式。
- **TileOP / pto-isa / SuperNPUBench**：C++ 写法已经存在（`Tile<...>` + TileOP 宏/函数 + inline asm），但语义落在手写 asm 而非 PTO IR；本方案可复用其类型/接口形状，把它们接回 PTOAS 优化链。
- **工业范式**：分块 IR（FlyDSL/StableHLO/rocMLIR 等）支持「前端只发 tile 级 op」；稳定契约需要版本化 `.pto` 子集；算子库模板匹配优先；前端不应自行插同步或做跨 tile 调度。调研至少核实了外部项目的公开程度并保留未核实项（见 `01-调研报告.md` §2.7、§7.4）。

**选择路线 A**，并确定以下关键决策（详见 `01-调研报告.md` §6.4）：
- D1 前端形态：out-of-tree Clang plugin 优先；
- D2 tile 建模：存储对象 + 就地写（引用语义），不是值语义；
- D3 函数边界：首批强制内联（C1）；
- D4 视图：库层可提供 ND 封装，但前端需能表达/校验 A5 所需 5D 约定；
- D5 不支持构造：一律明确诊断，不静默降级；
- D6 与 PTODSL 并列前端，共用 op 契约；
- D7 冻结版本化 `.pto` 子集契约；
- D8 形状/布局进类型，调度配置作属性/注解；
- D9 白名单 + 模板优先，未匹配即拒绝。

---

## 3. 问题2：Tile 编程所需 C++ 特性清单与工作量

### 3.1 需求来源
- PTOAS 自带 A5 测试库/样例（31+/300+ kernel 形态）、PTO-ISA `pto_tile.hpp` 与 A5 ST 代码、SuperNPUBench；按「模板与 NTTP / constexpr / 类与生命周期 / 函数封装 / 运行时标量与控制流 / 布局与地址」六类归纳。

### 3.2 特性—工作量映射（摘要）

| 特性族 | 源码用法 | Clang 可完成 | 接入层需要做的 | 阶段 |
|---|---|---|---|---|
| 模板类型/非类型参数 | `Tile<T, R, C, ...>`、枚举布局、编译期 options | 模板实例化、NTTP 求值 | 模板实参→`!pto.tile_buf` 描述；布局/ dtype 合法性查表 | 首批 |
| 编译期计算与分支 | `constexpr`/`if constexpr`/变量模板/concept | 求值并丢弃死分支 | 只下降选中分支；不进入死分支 | 首批 |
| 类、引用、生命周期 | Tile 对象、Tile 引用、Reader/Writer、迭代器 | 类模板/成员/引用绑定 | 对象身份→`alloc_tile`；同一 buffer 别名；析构/隐式副作用拒绝 | 首批（受限），Reader/迭代器/成员方法后续 |
| 函数封装/调用 | helper、模板函数、按引用/按值返回 | 名称解析、重载/模板推导 | 强制内联；不接受跨函数 tile ABI（C1） | 首批（仅 helper 内联） |
| 运行时标量/指针/控制流 | `long`/`bool` 参数、比较/逻辑、`for`、`if/else`、入口早退、`?:` | 完整类型检查/常量求值 | `arith`/`scf.for`/`scf.if`/`arith.select`、GM `pto.addptr`；诊断不支持的控制流 | 首批核心，后续扩展（while/break/多缓冲等） |
| 动态有效区 | 运行期行数/末尾有效行 | 类型静态 | `valid_row/col` 类型参数 + `minui`/循环内分配 + `partition_view` | 首批（已实测 row tail） |
| 多缓冲/数组/流水 | `multi_tile_buf`、`num_stages`、数组 | 数组/模板可解析 | 需要 buffer 维与调度注解模型 | 后续 |
| inline asm/手动同步/地址 | `asm volatile`、`TASSIGN`、`set_flag` | 语法可解析 | 不应暴露为首批；显式地址/同步属于受限后续，自动同步由 PTOAS 负责 | 后续/拒绝 |
| 异常/虚函数/RTTI/递归/堆分配 | — | — | 明确拒绝 | 无需求依据 |

### 3.3 映射规模与工作量估算
- 用固定快照 `b5af141c` 枚举 111 个 C++ 指令入口，与 241 个 PTO IR op 对比：102 个 1:1，9 个需特殊处理（`SETFMATRIX` 命名、4 个 `_FP` fixpipe 变体、2 个 fillpad 变体、TMADD/TMULA 缺口等）；按 A5 kernel/ST 频次分层 P0 18 个、P1 11 个。完整表见 `04-C++面-to-PTOIR-映射表.md`、`05-PTOIR-241.md`、`06-A5测试覆盖与用例计划.md`。
- **工作量**（不含后端）：纯人工原估首批最小可用约 **3–4 人月**（类型/视图/控制流/30 op/诊断与对拍）、做到真实 A5 kernel（vector + matmul + 动态形状）约 **10 人月（P0–P2）**、生产化（P3）约 **15 人月**。按 **1 名工程师 + AI Agent** 修订为：首批 **约 3–6 周**、P0–P2 **约 2–3.5 个月**、P0–P3 **约 4–6 个月**。AI 主要压缩编码、测试和文档迭代；语义判断、人工评审、上游适配和设备验证仍按人工时间计。

### 3.4 33 项 C++ 语义矩阵在原型中的实现状态（截至 v0.4.1）

> 这里给出的是当前原型的实现/验证状态，不是声称全部首批项已完成。`07-C++特性测试矩阵.csv` 是调研规划基线（状态「待开发」为旧规划标记）；最新状态以本节和 `12-多语义覆盖与机制迭代.md` 为准。

| 状态 | CPP 项 |
|---|---|
| 已识别并有正例 + 结构断言 | CPP001, CPP003, CPP004, CPP005, CPP006, CPP007, CPP008, CPP013, CPP014 |
| 部分支持（有明确边界 + 正反例） | CPP002（仅行主序；列主序拒绝）、CPP012（任意 start/end + 额外 long 参数，步长固定 ++）、CPP015（仅顶层入口 guard）、CPP016（仅 `auto&`/`const auto&`）、CPP017（声明名+注解+arity；hint 重载未建模）、CPP018（正例 + 失败断言）、CPP020（常量指针偏移 + 标量算术/比较；动态偏移拒绝）、CPP021（`[[pto::rows]]` 隐式动态行；显式构造/`-1` 未建模）、CPP022（块作用域 + 同名遮蔽已测；运行期分支声明分配未专测）、CPP027（纯标量 `&&`/`||`/`!`/`?:`；短路副作用与运行时/`-1` 除法拒绝） |
| 明确拒绝并有负例 | CPP009（聚合）、CPP010（成员方法）、CPP011（运算符/迭代器）、CPP023（Reader/Writer）、CPP024（非 void/按值返回）、CPP025（数组/多缓冲）、CPP026（while）、CPP028（continue 非顶层守卫）、CPP029（break）、CPP030（显式同步/手动地址）、CPP031（自定义 operator+）、CPP032（派生 Tile）、CPP033（异常/虚调用/堆分配） |

---

## 4. 问题3：代表性 C++ ↔ Davinci A5 IR 映射

### 4.1 核心映射规则

| C++ 侧 | PTO IR（A5 tile 级） | 说明 |
|---|---|---|
| `VecTile<T, R, C>` 局部对象 | `!pto.tile_buf<vec, RxCxT>` + `pto.alloc_tile` | 每个对象独立身份，不按形状合并；物理形状静态（C3） |
| `RowValues<R>` | `!pto.tile_buf<vec, Rx8xf32, valid=Rx1>` | 行归约标量存储；逻辑行数与物理存储分离 |
| `load/store` 的 GM 指针 + 块/行索引 | `make_tensor_view` + `partition_view` + `tload/tstore` | 静态模式 view `[blocks*R, C]`、offset `[i*R, 0]`；row 模式 view `[H, C]`、sizes 用 `valid_rows` |
| 计算原语（`add_into`、`sub_into`、`neg_into`、`exp_into`、`mul_into`、`div_into`） | `pto.tadd/tsub/tneg/texp/tmul/tdiv` | 一元/二元同类型逐元素；不得跨 shape/dtype |
| 行归约与广播（`row_max/row_sum/row_sub/row_div`） | `trowmax/trowsum` + `trowexpand` + `tsub/tdiv` | A5 PTOAS 0.79 实测需要归约 scratch 与显式 `trowexpand`；直接 block broadcast 会误读 padding |
| `for (long i = start; i < end; ++i)` | `scf.for %i = %start to %end step %c1` | 运行时循环；行模式要求 `start=0`、`step=RowHeight`、一个 row loop |
| `if (cond) ... else ...` / `if constexpr` | `scf.if` / 只下降选中分支 | 运行时条件支持 bool 参数、比较、逻辑表达式；不支持的副作用/除零/嵌套提前退出拒绝 |
| 顶层 `if (cond) return;` | `scf.if (not cond) { rest }` | 仅入口 guard（RowMode 顶层禁止）；循环内/嵌套 return 拒绝 |
| 循环体顶层 `if (cond) continue;` | `scf.if (not cond) { rest of loop body }` | 纯条件校验；嵌套 continue 与 RowMode 仍拒绝 |
| 纯标量 `cond ? a : b` | `arith.select`（i1/index） | 仅纯标量；不允许副作用或运行时除 zero/-1 |
| helper 函数调用 | 前端内联展开 | 参数支持 Tile 引用、指针、long/bool、循环索引；递归/非 void helper 拒绝；符合 C1 |
| 常量指针偏移 `a + 1024` | `pto.addptr` + view | 运行时偏移与任意指针转换当前拒绝 |
| 标量比较/布尔运算 | `arith.cmpi`（signed/unsigned 谓词）、`arith.xori/andi/ori` | bool 相等经整数提升识别；不支持整数真假隐式转换（`if (n)` 拒绝） |

### 4.2 实测示例

1. **运行时循环向量加法**（手写 IR 基线 `evidence/ex1_runtime_loop.pto`；原型 `tests/positive/v01.cpp`、`v02.cpp`、`v03.cpp`）：
   - C++ 用 `for (i < blocks)` 加载两块 Tile、相加、写回；
   - 输出 `scf.for` + `make_tensor_view` + `partition_view` + `tload/tadd/tstore`；旧版 18 个 P0 前端用例在 A5 双路径通过；`v01/v02/v04/v05` 等更早已通过真机数值验证。
2. **helper 封装**（手写对照 `evidence/ex2*`；原型 `tests/positive/v05.cpp`、`tests/semantics/positive/helper_args.cpp`）：
   - C++ 模板 helper 按引用接收 Tile 并传指针/索引；
   - 前端内联后生成单函数 IR（无 `func.call`），避免 C1 的跨函数 Tile 问题。
3. **稳定 Softmax（原型自动生成）** — `e2e/softmax/softmax.cpp` → `softmax.pto`：
   - 输入 16×64 f32，一颗 Tile 容纳整行；`row_max` 得到 `RowValues`，`row_sub` 通过 `trowexpand`+`tsub`，`exp_into`，`row_sum`，`row_div` 通过 `trowexpand`+`tdiv`，写回结果；数值稳定形式 `exp(x - max) / sum`。
   - 关键实测经验：PTOAS 0.79 中直接使用 `trowexpandsub`/`trowexpanddiv` 的归约含 padding 会被错误读取；前端改为显式 `trowexpand` + `tsub/tdiv` 后通过真实设备数值/保护区校验（3 组 blocks=0/1/3，最大绝对误差 ≤3.13e-8）。
4. **动态行尾块 Residual（原型自动生成）** — `e2e/residual.cpp` → `residual.pto`：
   - 三输入 `(a+b)-c`；`[[pto::rows]]` 模式用 16×64 物理 Tile 处理任意高度；循环内 `remaining = height - row`、`valid = min(remaining, 16)`，`alloc_tile valid_row` 与 `partition_view` 同步；
   - 真机 11 个高度（0,1,15,16,17,19,31,32,33,64,65）通过；验证了 19 行时末块 offset=16、有效 3 行，输出保护区保持哨兵。
5. **matmul（手写 IR 基线与 A5 约束）** — `evidence/ex3_a5_matmul.pto`：
   - 5 维视图 + MAT 布局 + `tload/tmov/tmatmul/tstore` 的 A5 手写样例在 VPTO 通过；**当前前端原型尚未实现 matmul/cube 生成**，这是后续阶段工作，不应混淆为已实现。

---

## 5. 集成边界、缺口、技术风险与维护成本

### 5.1 集成边界
入口：C++（受限子集 + 声明式 Tile API + Clang AST/模板实例化） → **Clang Plugin 前端（本原型）** → 版本化 `.pto` 文本（tile 级 IR, `pto.target_arch="a5"`） → PTOAS（布局、PlanMemory、InsertSync、TileFusion、TileLib 等全部沿用） → EmitC 或 VPTO → BiSheng/设备运行时。
前端**不**生成同步、不生成 VPTO 微码、不处理布局推断/内存规划/launch。

### 5.2 缺口与原型处理

| 缺口 | 证据/影响 | 原型处理 | 后续边界 |
|---|---|---|---|
| G1 跨函数 Tile 不被 A5 VPTO 接受 | `ex2*` 失败、`FoldTileBufIntrinsics` | 前端内联 helper（递归/非 void 拒绝） | 若需跨函数 ABI 属后端改动 |
| G2 5D 视图/布局约束 | `ex3*` 与 `mma2d_a5_vpto_error.log` | 当前仅支持连续行主序 2D 静态视图；列主序拒绝 | 后续 view/layout 建模（#229） |
| G3 物理 shape 静态、valid 动态 | `PTOTypeDefs.td` | `RowValues`、`[[pto::rows]]` 设计；`valid_row` 操作数 + `minui` | 显式 valid 构造/capacity 校验后续 |
| G4 A5 cube 默认 bridge | `cube_tmatmul_e2e.pto` | 未实现 matmul | 后续 P2；不要承诺微码级优化 |
| G5 while/break/early exit | 既有 SIMT 用例；tile 形态未验 | 支持入口 guard、循环顶层 continue；while/break/非顶层 return 拒绝 | 需结构化控制流重构后扩展 |
| G6 tile_buf 生产者封闭 | `ex2*` | 以局部存储对象身份管理，不把 tile 当普通值 | 保持对象语义 |
| G7 A3/A5 分叉 | 同语义合法布局不同 | 前端目标 A5，显式 `--pto-arch=a5` 回归 | 双目标需单独验证 |

其他已实测原型 bug/约束（均在 `REVIEW.md` 与 `12-多语义覆盖与机制迭代.md` 记录）：AST 隐式副作用（cleanup/VLA）、const/volatile 目的参数（含显式模板实参）、作用域/动态行泄漏、helper 指针 const 收窄、无符号常量截断、受保护除零及 `INT64_MIN/-1` 溢出、末尾 continue 条件丢弃等，均已修复并加回归。

### 5.3 技术风险
- **LLVM/Clang/PTOAS 版本耦合**：Clang plugin 需与目标 LLVM 头文件和 ABI 匹配；插件版本校验只保证数值三元组一致，不等价跨发行版 ABI。PTOAS 位于 LLVM19 分支，前端需跟随其版本节奏（纯人工原估每次大版本 2–4 人周；AI Agent 辅助下约 1–2 人周加人工审查）。
- **C++ 语义长尾**：模板/隐式转换/求值边界很容易滑向通用 C++ 编译器；必须坚持声明式子集 + fail-closed 诊断。原型中已实现白名单与多轮负例。
- **后端合法性与语义正确性分离**：PTOAS 接受 IR 不等于数值正确（softmax 广播问题）；每个语义必须经过 IR 结构断言 + A5 文本编译 + 真机数值/保护区三层验证。
- **测试基础设施与契约漂移**：`.pto` 语法/op 表随 PTOAS 演进；应将允许的 op/类型/属性版本化（D7），并做共享 manifest 测试。
- **维护成本**：见原报告 §5.4（纯人工原估新增 op 0.5–2 人日/op、新语言特性 5–15 人日/特性、对拍/测试为持续 10–15% 投入）；AI Agent 辅助下编码/测试/文档部分可按约 1/3–1/2 折算，语义审查、人工评审和设备验证不折算。

---

## 6. 建议结论、首批范围与分阶段工作

### 6.1 结论
**有条件可行**。建议推进，但必须接受 C1–C3 与受限 C++ 子集，并避免“先通用 lowering 再恢复 tile”的路线；原型已证明 P0/P1（包括动态尾块与行 Softmax）在 A5 上可数值通过。

### 6.2 首批范围（调研结论，与原型覆盖对比）
- **类型**：`VecTile`/`RowValues`、静态物理 shape、动态有效行（row mode）；布局先限定 row-major；`Global` 视图/切片作为后续扩展；多缓冲/数组后续。
- **计算 op**：首批原报告列出 `tload/tstore/tadd/tsub/tmul/tdiv/texp/tlog/tcmp/tcvt/tfillpad/tmov/tmatmul` 等；原型已落地 elementwise 加减乘除/neg/exp、行 max/sum、行广播 sub/div；matmul 未实现。
- **控制流**：运行时 `for`、`if/else`、顶层入口 return、循环顶层 continue、纯标量 `?:`/比较/逻辑；while/break/嵌套 return 待后续。
- **函数**：单函数/强制内联 helper；跨函数 Tile ABI 不承诺。
- **目标**：A5（后续同时回归 A3 时需独立验证）。

### 6.3 分阶段建议与估算（含 AI Agent 辅助口径）

| 阶段 | 原目标 | 目前进展 | 纯人工原估 | 1 名工程师 + AI Agent 估算 |
|---|---|---|---|---|
| **P0 可行性原型** | 打通 C++ → `.pto` → A5 EmitC/VPTO | 已完成补充原型（超出 #199 必交范围）：受限 C++ 子集、helper 内联、运行时循环、动态尾块、行 Softmax、真机数值；不是通用编译器 | 1–2 人月 | **1–2 周**（本次受限原型核心迭代约 3 个工作日；不含环境/设备等待） |
| **P1 首批可用** | vector elementwise + 动态 valid + 诊断 + 20 用例 + 真机 | 已覆盖其中部分（加减乘除/exp、归约/广播、尾块、条件）；视图/切片/显式 valid 构造与部分控制流未完成；多语义前端 75 unittest | +3–4 人月 | **+3–6 周** |
| **P2 matmul/融合/多缓冲** | 5D 视图 + cube + 多缓冲 | 手写 IR 基线验证后端可行；前端未实现 | +3–4 人月 | **+4–8 周**（P0–P2 合计约 2–3.5 个月） |
| **P3 生产化** | 稳定语言子集、错误码、CI、双目标、文档 | 尚未开展（当前为实验原型/研究交付） | +4–6 人月 | **+2–3 个月**（P0–P3 合计约 4–6 个月） |

> 估算口径：1 名熟悉编译/MLIR 的工程师 + AI Agent；AI 负责代码、测试、文档的快速生成与多轮自检，工程师负责语义判断、人工评审、集成和真机验证。不含设备排队/不可用等待和上游大版本切换，建议保留约 ±50% 不确定性；不能按 AI 生成速度线性压缩生产化与硬件验证。

---

## 7. 开发与验证结果（原型 v0.4.1）

### 7.1 原型结构
代码在 `work/clang/examples/PTO/`（分支 `pto-199-ast`），组件：
- `include/pto/Tile.h`、`Operations.h`：声明式 `VecTile`/`RowValues`/原语接口；
- `lib/PTOFrontendAction.cpp`、`Kernel.cpp`：Clang plugin 注册、核函数签名/类型检查、layered diagnostics；
- `lib/ExprLowering.cpp`、`StmtLowering.cpp`、`CallLowering.cpp`、`Lowering.h`：作用域对象身份、初始化数据流、结构化语句/循环/条件、操作注册、helper 内联、标量表达式；
- `lib/PTOIRBuilder.*`：文本 PTO IR 发射（类型别名、SSA、region、view/partition/op）；
- `lib/Operations.def`：`PTO_OP(form, arity, annotation, name, mnemonic)` 注册表；
- `tests/`、`e2e/`、`CMakeLists.txt`、`ptoc`：正反回归、安装/打包验证、真机脚本。

### 7.2 机制与覆盖（v0.4.1）
- 基础：类型别名、`constexpr`/`static_assert`、`if constexpr`、模板 helper（推导/显式/多形状特化）、Tile 引用 alias、常量/动态行；
- 0.4.1 新增：标量比较（signed/unsigned）、`!`/`&&`/`||`/bool 相等、入口 return guard、循环 continue guard、标量别名与计算表达式、helper 指针/标量/布尔/循环索引参数及 const 收窄、常量指针偏移、额外 `long` 标量参数、一般 `for` start/end、纯标量 `?:`（`arith.select`）；
- fail-closed：显式 const/volatile 模板目的参数、受保护除法（运行时/`-1`）、末尾有副作用 continue、循环/嵌套 return、while、嵌套 continue、break、数组/多缓冲、派生 Tile、聚合、成员方法、非 void helper、throw/new、VLA alias、cleanup/volatile 等均有负例或明确诊断；
- 源码与测试：`tests/positive` 21、`tests/negative` 24、`tests/semantics/positive` 27、`tests/semantics/negative` 27；75 个 unittest 方法。

### 7.3 分层验证结果（严格区分层级）

| 层级 | 结果 | 证据 |
|---|---|---|
| **前端结构/回归** | **通过**：从提交 `1e9c92d`（v0.4.1）干净源码重新构建；CTest `frontend`（75 unittest）与 `driver` 全通过；TGZ 解包运行输出与 `expected.pto` 一致 | `packages/041-final-tests.log`；包 `pto-frontend-0.4.1-*.tar.gz`（sha256 见 §9） |
| **PTOAS A5 文本（EmitC+VPTO）** | 0.3.x/0.4.0 阶段 18/21/22 个正例双路径通过（含 softmax）；早期多语义 8 个 fixture（`alias, constexpr_static, if_constexpr_keep, conditions, entry_guard, helper_args, auto_ref, scalar_alias`）双路径通过 | `packages/031-a5.log`、`packages/040-compile.log`（早期 fixture 逐条 PASS） |
| **A5 真机数值/保护区** | **通过**：`residual` 11 个高度全过（`residual-run.log`/`031-residual.log`）；`softmax` blocks 0/1/3 全过（`040-softmax-final.log`，max abs error ≤3.13e-8）；更早 38 项 P0 验证通过（`03-r2.log`） | 见对应日志；仅 VPTO 路径上板，EmitC 未做设备执行 |
| **新多语义 fixture 的 A5** | **未完成/待复验**：`scalar_expr, else_init, range_loop, derived_bound, pointer_offset, unsigned_cmp, helper_const_narrow, helper_scalar_expr, ternary, bool_compare, continue_guard, trailing_continue, helper_two_shapes, namespace_alias, block_shadow, constexpr_local, helper_pointer_offset, const_divisor, guard_braced` 等仅完成前端与 IR 结构验证；`e2e/semantics/guard_cond` 真机验证未运行 | `packages/a5-host-timeout.log`；`e2e/semantics/README.md`；`tests/semantics/run_a5.sh` 已准备 |

**不能声称的结论（重要）**：
- 不声称最新 v0.4.1 或新增多语义已完成 A5 PTOAS/设备数值验证（`pto238` 自 2026-12-16 19:26 起连接超时，从本机与 build-x86 均 TCP 不通；build-x86/blue63/quark125 无 ptoas、无法联网安装、本地无缓存 wheel）。
- 不声称 v0.4.1 之前的 v0.4.0 包等同于最新代码包；v0.4.1 已重新打包并完成前端/CTest 验证，但上述新增语义仍缺设备验证。
- 不声称支持通用 C++、全部 241 op、全部 33 项首批特性、matmul 前端生成、跨函数 Tile ABI、多缓冲/数组、while/break、成员方法、用户聚合、列主序、运行时物理 shape、性能/越界读取安全。
- 不声称 softmax/residual 覆盖所有形状/列/dtype/NaN/Inf/partial rows：softmax 仅 16×64 f32 整行，residual 仅 16×64 f32/64 列/11 个高度；设备数值仅走 VPTO。
- 不把外部项目未核实项说成事实；详见 `01-调研报告.md` §7.4。

### 7.4 设备阻塞记录
- 2026-12-16 19:26 后至 21:10+，`ssh pto238`（123.60.114.238:10118）持续连接超时；`build-x86` 对同一地址 TCP 也超时；证据 `packages/a5-host-timeout.log`。
- 恢复后执行命令（设备机加载 CANN/PTOAS 环境后）：
  - 批量前端 + PTOAS 双路径：`PTOC=$PWD/build/bin/ptoc bash tests/semantics/run_a5.sh /tmp/sem_a5`
  - 新增语义设备用例：`DEVICE=<id> bash e2e/semantics/run.sh device`（期望 `PASS blocks={0,1,3} write={0,1} guards=ok` 六行）
- 该阻塞不影响 #199 调研结论和已完成的开发交付，但必须在后续声明这些语义“A5 已验证”前补做。

---

## 8. 架构演进审视与后续 issue

由独立只读子 Agent 总体审视当前框架（v0.4.1，提交 `1e9c92d`/远端 `0827b9b`）的结论：

> **当前受限子集（同形 op、helper 内联、规范循环/行模式、行主序连续视图）的框架足够继续迭代；但进入视图/布局（CPP019）、显式动态有效区（CPP021）、多缓冲/数组（CPP025）、一般控制流（CPP012/CPP015/CPP028）、或 MLIR 原生 builder 之前，必须先做一次 0.5 架构前置，不能继续把逻辑塞进中心函数。**

四个架构前置方向：
1. **TileType 描述符化**：目前 `Rows/Cols/DType/Order/DynamicRows/RowScalar` 压缩过度，layout 的 `col_major` 分支不可达；视图/有效区/buffer 维无法承载。需拆分 Kind、物理 shape、dtype、layout/stride、buffer 维、有效区策略；`tileShape()` 表驱动。
2. **Builder 去隐式全局状态、抽值与区域上下文**：当前只有一个 `Loops` 栈、一个 `ValidRows`、`Prologue` 提前提升；嵌套循环/多动态循环/局部窗口/动态偏移/MLIR 后端都会破坏。需要显式循环/区域/上下文接口与纯 printer 后端。
3. **结构化控制流与初始化分析泛化**：当前单 `Env.Index`、单调 `Initialized` 集合、`RowStep`/`RowLoopUsed` 可变字段无法支持 break/循环内 return/多 row loop 等；需要循环栈、区域数据流 kill/join 与 loop-carried 分析。
4. **Operation 注册表角色化**：`.def` 目前只有元数据，操作数角色、类型/shape 约束、Reduce 的 scratch 与 Broadcast 的 `trowexpand` 展开硬编码在 `CallLowering/compute` 与 `PTOIRBuilder`；需要角色/约束/handler 与目标策略分离。

已据此创建后续 issue：**[#229](https://github.com/LinxISA/llvm-project/issues/229)**，提出两阶段：
- **阶段 A（0.5 架构前置，保持当前 IR 语义不变）**：值/区域上下文和后端接口、Tile 描述符、Operation 角色化、共享 manifest/IR 校验器与设备脚本；验收要求现有 75 测试与 `expected.pto` 等价。
- **阶段 B（语义扩展，按类单独验收）**：先做 CPP019 视图/切片 + CPP021 显式动态有效区，再考虑多缓冲/数组与一般控制流；MLIR 原生 builder 暂缓至接口稳定。

---

## 9. 证据索引与复现

| 路径 | 内容 |
|---|---|
| `01-调研报告.md` | 完整调研报告（基线、路径比较、特性表、映射、边界、风险与分阶段建议） |
| `02-证据索引.md` | 结论→源码行号/实验命令/URL；未核实清单 |
| `04-C++面-to-PTOIR-映射表.md`、`05-PTOIR-241.*`、`06-*` | 映射与 op 覆盖计划 |
| `07-C++特性测试矩阵.csv`、`07-C++特性与测试计划.md` | 33 项语义规划基线（状态以本文件§3.4与12文档为准） |
| `12-多语义覆盖与机制迭代.md` | 多语义矩阵、机制迭代、子 Agent 检视记录（含修复历史） |
| `packages/041-final-tests.log` | v0.4.1 干净构建 + CTest + 解包验证 + 75 unittest 日志 |
| `packages/040-build.log`、`040-compile.log`、`040-softmax-final.log`、`031-*.log`、`03-r2.log`、`residual-run.log` | 历史构建、PTOAS A5 编译与真机数值证据 |
| `packages/a5-host-timeout.log` | 设备机不可达证据 |
| `work/clang/examples/PTO/` | 插件源码、测试、e2e、README、REVIEW.md、ISSUE199-FINAL.md（本文件） |
| `work/clang/examples/PTO/tests/semantics/README.md` | 多语义用例状态与限制 |
| `work/clang/examples/PTO/e2e/README.md`、`e2e/semantics/README.md` | 端到端 Residual、Softmax、guard/compare 设备验证说明 |

### 最终包（v0.4.1）
- `packages/pto-frontend-0.4.1-llvm18.1.3-Linux-x86_64.tar.gz`（sha256 `3dd04dffa97d1e67ca402e91a3c9f0e1f77c013425e88c4c91d00fd5c540bd43`）
- `packages/pto-frontend-0.4.1-source.tar.gz`（sha256 `5d2417542df3b54f0a4ce7c7fb160264992c93e9d7b591ba237d128ba536ad39`）

### 复现命令
```sh
# 前端构建与测试（Clang 18.1.3 / Linux x86-64）
cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=clang++-18 \
  -DCLANG_INCLUDE=/path/to/llvm-18/include -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ctest --test-dir build --output-on-failure
PTO_PLUGIN=$PWD/build/lib/PTO.so CLANG=clang++-18 \
  python3 -m unittest discover -s tests -q

# 批量生成正例 IR（有 ptoas 时自动跑 EmitC+VPTO）
PTOC=$PWD/build/bin/ptoc bash tests/semantics/run_a5.sh /tmp/sem_a5

# 已准备的真机脚本（设备恢复后）
PTOC=$PWD/build/bin/ptoc DEVICE=<id> bash e2e/semantics/run.sh
```

### 发布记录（GitHub）
- 问题1 路线与选型：[#199 comment 7579256495](https://github.com/LinxISA/llvm-project/issues/199#issuecomment-7579256495)
- 问题2 特性矩阵：[#199 comment 7693747443](https://github.com/LinxISA/llvm-project/issues/199#issuecomment-7693747443)
- 问题3 映射与原型：[#199 comment 7712200118](https://github.com/LinxISA/llvm-project/issues/199#issuecomment-7712200118)
- P0 进展与 A5 验证：[#199 comment 7718277985](https://github.com/LinxISA/llvm-project/issues/199#issuecomment-7718277985)
- 最终交付件：本文件及 [#199 最终交付评论](https://github.com/LinxISA/llvm-project/issues/199#issuecomment-7772914398)
- 后续演进 issue：**[#229](https://github.com/LinxISA/llvm-project/issues/229)**

### 待评审确认的决策项（沿用原报告）
D1–D9（前端形态、tile 对象语义、强制内联边界、5D 视图策略、不支持构造拒绝、与 PTODSL 共用契约、`.pto` 子集冻结、调度属性分离、白名单+模板优先）以及后续 #229 的阶段 A/B 范围。原型代码与测试分支可按上述复现命令独立验证；外部项目未核实项清单见 `01-调研报告.md` §7.4。

---

*本交付件合并了 #199 要求的调研结论与补充原型的开发/验证结果。原型不是 #199 原定必交付项；所有未完成或未验证项已显式标注，未将前端验证等同于 A5 设备验证。*
