# App_DualBank 项目修改记录 — 适配 Bootloader（BankA 单分区）

> **基础项目**：`BootLoader20250714_UDS_tasking622`  
> **目标**：将 `App_DualBank` 改造为标准的 **Application（应用程序）**，使其能被 Bootloader 跳转启动，并提供应用层 UDS 服务。  
> **当前分区策略**：单 BankA 分区（双分区预留，后续可扩展）。

---

## 一、总体修改概览

| 序号 | 修改文件 | 修改类型 | 说明 |
|------|----------|----------|------|
| 1 | `AppSw/Tricore/App_UDS/uds_cfg.h` | 配置切换 | 编译模式从 Bootloader 切换为 APP |
| 2 | `AppSw/Tricore/Main/Cpu0_Main.c` | 逻辑调整 | 移除 Bootloader 自跳转行为，增加 APP 启动成功通知 |
| 3 | `AppSw/Tricore/App_UDS/uds_app.c` | 核心重构 | 服务表重构：新增/删除/屏蔽应用层服务 |
| 4 | `AppSw/Tricore/App_UDS/uds_app.h` | 声明补充 | 新增 0x2F 服务函数声明 |
| 5 | `App_DualBank.lsl` | 链接脚本 | 重置向量、BMHD 全部迁移至 BankA 起始地址 |
| 6 | `IfxCpu_CStart0.c` | 启动代码 | BMHD_0 指向 BankA，BMHD_1 预留 BankB |

---

## 二、详细修改说明

### 2.1 `uds_cfg.h` — 切换诊断模式

**修改内容：**
```c
// 修改前
//#define DIAGNOSTIC_MODE_FOR_APP
#define DIAGNOSTIC_MODE_FOR_BOOTLOADER

// 修改后
#define DIAGNOSTIC_MODE_FOR_APP
//#define DIAGNOSTIC_MODE_FOR_BOOTLOADER
```

**影响：**
- 全局宏 `DIAGNOSTIC_MODE_FOR_APP` 被激活。
- `uds_app.c` 中所有 `#ifdef DIAGNOSTIC_MODE_FOR_APP` 条件编译块生效。
- Bootloader 专属服务（0x34/0x36/0x37）被自动屏蔽。

---

### 2.2 `Cpu0_Main.c` — 应用层入口改造

**修改前（Bootloader 行为）：**
- 调用 `Boot_DualBank_SelectAndJump()` 尝试跳转到活动 Bank。
- 若跳转失败，才留在当前程序继续执行 Bootloader 主循环。

**修改后（APP 行为）：**
- **移除** `Boot_DualBank_SelectAndJump()`。  
  → APP 不应再尝试跳转，它是由 Bootloader 跳转进来的。
- **新增** `Boot_DualBank_ClearBootAttempts()`。  
  → 通知 Bootloader "APP 已成功启动"，清零启动尝试计数器，防止 Bootloader 误判死机而回滚。
- 保留 `AppBL_init()` 与 `AppBL_main()`：复用已有的 CAN / UDS 初始化与主循环。

**关键代码：**
```c
/* Dual Bank: initialize flag system (APP mode, no jump) */
Boot_DualBank_Init();

/* APP mode: notify bootloader that APP started successfully */
Boot_DualBank_ClearBootAttempts();

/* Init UDS / CAN diagnostics */
AppBL_init();
```

---

### 2.3 `uds_app.c` — UDS 服务表重构（核心）

#### 2.3.1 服务表 `gs_astUDSService[]` 调整

根据 **Bootloader vs Application UDS 服务矩阵** 进行增删改：

| SID | 服务名 | Bootloader | Application | 本次处理 |
|-----|--------|:----------:|:-----------:|----------|
| 0x10 | DiagnosticSessionControl | ✅ | ✅ | 保留，会话限制不变 |
| 0x11 | ECUReset | ✅ | ✅ | 保留，**会话改为 Default+Extended** |
| 0x27 | SecurityAccess | ✅ | ✅ | 保留，**会话改为 Extended** |
| 0x28 | CommunicationControl | ⚠️ | ✅ | 保留，**会话改为 Default+Extended** |
| 0x22 | ReadDataByIdentifier | ⚠️ | ✅ | **新增** |
| 0x23 | ReadMemoryByAddress | ⚠️ | ⚠️ | 保留（可选） |
| 0x2E | WriteDataByIdentifier | ⚠️ | ✅ | 保留，**会话改为 Extended** |
| 0x2F | InputOutputControlByLocalIdentifier | ❌ | ✅ | **新增** |
| 0x31 | RoutineControl | ✅ | ⚠️ | 保留，**仅保留 jumpToBL** |
| 0x34 | RequestDownload | ✅ | ❌ | **删除** |
| 0x36 | TransferData | ✅ | ❌ | **删除** |
| 0x37 | RequestTransferExit | ✅ | ❌ | **删除** |
| 0x19 | ReadDTCInformation | ❌ | ✅ | **新增** |
| 0x14 | ClearDiagnosticInformation | — | ✅ | **新增** |
| 0x85 | ControlDTCSetting | ❌ | ✅ | 保留，**会话改为 Extended** |
| 0x3E | TesterPresent | ✅ | ✅ | 保留，**会话改为 Default+Extended** |

#### 2.3.2 新增服务实现

**1) 0x22 ReadDataByIdentifier**
- 遍历现有 `g_rwDataTable[]`（已包含 F15A、F190 等 DID）。
- 支持 RAM / DFlash / EEPROM 三种存储介质的读取（DFlash/EEPROM 当前返回 0 占位，需后续根据实际存储驱动完善）。
- 返回格式：`62 DID_H DID_L data...`

**2) 0x19 ReadDTCInformation**
- 支持子功能：
  - `0x01` — reportNumberOfDTCByStatusMask
  - `0x02` — reportDTCByStatusMask
  - `0x0A` — reportSupportedDTC
- 调用 `uds_dtc.c` 中已有的 `getDTCCountByStatusMask()`、`getDTCByStatusMask()`、`getDTCSupportedDtc()`。

**3) 0x14 ClearDiagnosticInformation**
- 接收 3 字节 GroupOfDTC（`FF FF FF` 为全部清除）。
- 调用 `clearDTCByGroup()` 完成清除。
- 返回格式：`54`

**4) 0x2F InputOutputControlByLocalIdentifier**
- 占位实现，预留产线测试/执行器控制接口。
- 当前支持测试 DID：`0xF1A0`、`0xF1A1`。
- 返回格式：`6F DID_H DID_L controlType [data...]`

#### 2.3.3 0x31 RoutineControl — Application 模式精简

在 `RoutineControl0x31()` 函数开头增加 **App 模式短路逻辑**：

```c
#ifdef DIAGNOSTIC_MODE_FOR_APP
    /* APP mode: only support jumpToBL (return to bootloader) via RoutineControl 0x02 */
    if (subFunc == 0x02u && m_pstPDUMsg->aDataBuf[2] == jumpToBL) {
        *(uint16*) RAM_BOOT_MODE_Addr = RAM_BOOT_MODE_APP;
        /* ... 返回肯定响应 ... */
        return;
    }
    SetNegativeErroCode(..., NRC_SUBFUNCTION_NOT_SUPPORTED, ...);
    return;
#endif
```

**说明：**
- App 模式下，RoutineControl 仅支持 `0x31 02 xx` 的 `jumpToBL`（回退到 Bootloader）。
- 其余子功能（擦除 Flash、CRC 校验、激活 Bank 等）全部返回 **子功能不支持**。
- 若后续需要增加产线自检例程，可在 `#ifdef DIAGNOSTIC_MODE_FOR_APP` 块内扩展。

---

### 2.4 `uds_app.h` — 函数声明补充

新增以下静态函数声明：
```c
static void InputOutputControlByLocalIdentifier0x2F(struct UDSServiceInfo* i_pstUDSServiceInfo, tUdsAppMsgInfo* m_pstPDUMsg);
```

（`ReadDataByIdentifier0x22`、`ReadDTCInformation0x19`、`ClearDTCInformation0x14` 的声明在原头文件中已存在，本次补充实现。）

---

### 2.5 `App_DualBank.lsl` — BankA 单分区链接脚本

#### 核心地址迁移

| 项目 | 原地址（Bootloader） | 新地址（App BankA） | 说明 |
|------|---------------------|---------------------|------|
| `RESET` | `0x80000020` | `0x80020020` | APP 复位向量 |
| `bmh_0` | `0x80000000` | `0x80020000` | BankA BMHD |
| `bmh_1` | `0x80020000` | `0x80100000` | **预留 BankB BMHD** |
| `reset` group | `0x80000020` | `0x80020020` | `_START` 入口 |
| `interface_const` | `0x80000040` | `0x80020040` | 接口常量区 |

#### BankA Hex 范围

- **Cached**：`0x80020000` ~ `0x80100000`
- **Uncached**：`0xA0020000` ~ `0xA0100000`
- **容量**：896 KB（S8 ~ S22）
- **Reserved 分区保留**：
  - `App_Resverd_s8_s17`  @ `0xA0020000`  384 KB
  - `App_Resverd_s18_s22` @ `0xA0080000`  512 KB
  - `App_Resverd_s23_s24` @ `0xA0100000`  512 KB（BankB，预留）
  - `App_Resverd_s25_s26` @ `0xA0180000`  512 KB（BankB，预留）

> **注意**：当前为单 BankA 测试阶段，BankB 保留区仅作占位。后续切双分区时，只需重新启用 BankB 相关配置即可。

---

### 2.6 `IfxCpu_CStart0.c` — 启动模式头适配

#### BootModeHeader_0（BankA）
```c
const uint32 BootModeHeader_0[] = {
    0xA0020020,     /* STADBM: BankA uncached start + 0x20 */
    0xB3590170,     /* BMI: 内部 Flash 启动，外部晶振 */
    0xA0020020,     /* ChkStart */
    0xA0020020,     /* ChkEnd */
    /* CRCrange / CRChead 为占位值，若需 standalone 启动请用 Infineon 工具重新计算 */
    ...
};
```

#### BootModeHeader_1（BankB，预留）
- 地址：`0x80100000`（由 `.lsl` 中 `bmh_1` 指定）
- STADBM：`0xA0100020`（BankB uncached start + 0x20）
- 同样为 CRC 占位值，供后续双分区扩展使用。

---

## 三、UDS 服务矩阵最终状态

### 诊断与通信管理

| SID | 英文名称 | 会话要求 | 安全等级 | 说明 |
|-----|----------|----------|----------|------|
| 0x10 | DiagnosticSessionControl | Default / Programming / Extended | None | Programming(0x02) 会触发复位进入 Bootloader |
| 0x11 | ECUReset | Default / Extended | None | 支持 Hard Reset / Soft Reset |
| 0x27 | SecurityAccess | Extended | None → Level1/2 | 解锁高级配置权限 |
| 0x3E | TesterPresent | Default / Extended | None | 维持诊断会话 |
| 0x85 | ControlDTCSetting | Default / Extended | Level 1 | 控制 DTC 记录与冻结帧 |
| 0x28 | CommunicationControl | Default / Extended | Level 1 | 刷写前关闭非诊断报文 |

### 数据传输

| SID | 英文名称 | 会话要求 | 安全等级 | 说明 |
|-----|----------|----------|----------|------|
| 0x22 | ReadDataByIdentifier | Default / Extended | None | 读取 VIN、零件号、传感器数据 |
| 0x2E | WriteDataByIdentifier | Extended | Level 1 | 写入 VIN、配置字、指纹信息 |
| 0x23 | ReadMemoryByAddress | Default / Extended | None | 按地址读取（可选保留） |
| 0x2F | InputOutputControlByLocalIdentifier | Extended | Level 1 | 执行器控制占位（产线测试） |

### 刷写服务

| SID | 英文名称 | Application 支持 | 说明 |
|-----|----------|:----------------:|------|
| 0x31 | RoutineControl | ⚠️ 可选 | 仅支持 `jumpToBL` 回退 Bootloader |
| 0x34 | RequestDownload | ❌ | Bootloader 专属 |
| 0x36 | TransferData | ❌ | Bootloader 专属 |
| 0x37 | RequestTransferExit | ❌ | Bootloader 专属 |

### 故障管理

| SID | 英文名称 | 会话要求 | 安全等级 | 说明 |
|-----|----------|----------|----------|------|
| 0x19 | ReadDTCInformation | Default / Extended | None | 读取当前/历史故障码 |
| 0x14 | ClearDiagnosticInformation | Default / Extended | Level 1 | 清除故障码 |

---

## 四、后续建议与注意事项

### 4.1 编译与烧录
1. 在 **TASKING Eclipse** 中导入 `App_DualBank` 项目。
2. 清理并重新编译，确认无 `#ifdef` 相关编译错误。
3. 生成的 `.hex` 文件起始地址应为 **`0x80020000`**（BankA）。
4. 先烧录 `BootLoader20250714_UDS_tasking622`（Bootloader），再通过 Bootloader 的 UDS 0x34/0x36/0x37 服务将 App hex 下载到 BankA。

### 4.2 测试要点
- **0x10 02**：App 收到 Programming Session 后，会设置 RAM 标志 `0xA4A5` 并在肯定响应发送完成后执行软复位，重新进入 Bootloader。
- **0x31 02 jumpToBL**：App 中通过 RoutineControl 主动请求回退 Bootloader。
- **Bank 验证**：Bootloader 启动时会读取 DFlash 标志区验证 BankA 有效性。确保 App 编译后通过 Bootloader 的 CRC / 有效性检查机制。

### 4.3 BMHD CRC 占位值
- `BootModeHeader_0` 和 `BootModeHeader_1` 中的 `CRCrange` / `CRChead` 为**从原 Bootloader 复制过来的占位值**。
- **如果直接用 debugger 单独烧录 App（不经过 Bootloader）**，需使用 **Infineon MemTool** 或 **IfxBmhdGenerator** 根据新的 STADBM 重新计算 CRC，否则硬件 BMHD 校验会失败，导致无法启动。
- **正常使用流程（Bootloader 跳转）不受 CRC 影响**，因为 Bootloader 直接跳转到 `0xA0020020`，不走 BMHD 校验。

### 4.4 双分区扩展（后续）
当前已预留以下双分区基础设施：
- `.lsl` 中 `bmh_1` 已放置在 `0x80100000`。
- `BootModeHeader_1` 已指向 `0xA0100020`。
- `Boot_DualBank.c` 中的 A/B Bank 切换逻辑原样保留。

**切双分区时仅需：**
1. 编译两份 App hex（一份 BankA、一份 BankB），或同一份 hex 分别刷入两个 Bank。
2. 在 `uds_app.c` 的 `RoutineControl0x31` App 模式块中，按需扩展 Bank 切换 / 校验例程。
3. 在 Bootloader 中通过 0x31 0xDFFF 完成 CRC 校验与 Bank 激活。

---

## 五、修改文件清单

```
App_DualBank/
├── AppSw/Tricore/App_UDS/uds_cfg.h          (诊断模式切换)
├── AppSw/Tricore/Main/Cpu0_Main.c           (入口逻辑调整)
├── AppSw/Tricore/App_UDS/uds_app.c          (服务表重构 + 新增实现)
├── AppSw/Tricore/App_UDS/uds_app.h          (新增 0x2F 声明)
├── App_DualBank.lsl                         (BankA 链接脚本)
└── IfxCpu_CStart0.c                         (BMHD 指向 BankA)
```

---

*修改时间：2026-05-09*  
*基于 Bootloader 项目：`BootLoader20250714_UDS_tasking622`*
