# MSPM0G3507 Track 循迹板

基于 TI MSPM0G3507 和 FreeRTOS 的八路循迹板固件，包含 ADC 采集、8 点滑动平均、逐路阈值判断、LED 显示、ICM20608 姿态解算及 UART 通信。此仓库不包含主车电机控制程序。

## 工程

- `Track/`：循迹板应用，CCS 工程名称为 Track。
- `freertos_builds_LP_MSPM0G3507_release_ticlang/`：配套 FreeRTOS 库工程。

## 开发环境

- Code Composer Studio 20.5.1
- MSPM0 SDK 2.10.00.04（需另行安装）
- TI Arm Clang 4.0.4.LTS
- SysConfig 1.27.1
- XDS110，目标芯片 MSPM0G3507

在 CCS 中导入以上两个工程，先编译 FreeRTOS 依赖，再编译 Track。保留了 .project、.cproject、.ccsproject 文件；编译输出不纳入版本管理。依赖 SDK 的链接资源需要通过 CCS 的 SDK 路径配置解析。

## 校准阈值

`Track/Driver/track.h` 中的 s1 至 s8 默认值：

`547, 328, 241, 244, 246, 261, 505, 948`

s1 为最右侧，s8 为最左侧。ADC 大于对应阈值时置位。阈值来自当前板子的黑白测试，不保证适用于其他安装高度、环境或板子。

启动时优先加载有效 Flash 参数；修改代码默认值时，需要相应处理已有 Flash 参数。当前 `Track/source/param.c` 中参数版本为 2，默认值也用于恢复参数。

## 通信

- 数据 UART：PA28 TX、PA31 RX，115200 baud。
- 参数 UART：PB15 TX、PB16 RX，115200 baud。
- 数据帧：AA 03 TRACK YAW_L YAW_H CRC8。航向角为小端有符号整数，单位 0.01 度；CRC-8/ATM 覆盖长度和载荷。

## 验证与限制

已完成编译及全黑/全白基本识别测试；窄线动态循迹、单路传感器故障容错尚未验证。串口链路曾出现异常字节，原因未确认。滞回、归一化、故障通道处理等建议尚未实现。

代码由 AiliuCheng58/car_race 的 Track 源码迁移并加入当前板子的校准值：
https://github.com/AiliuCheng58/car_race/tree/main/Track

保留各源文件原有版权与许可声明。
## 在 VS Code 中编译和烧录

用 VS Code 打开仓库根目录 `D:\Track_Project`，不要只打开 Track 子目录。

- 编译：`Ctrl+Shift+B`，默认执行 `Track: Build`。
- 完整重编译：菜单 Terminal → Run Task，选择 `Track: Rebuild`。
- 编译并烧录：菜单 Terminal → Run Task，选择 `Track: Build and Flash (XDS110)`。

烧录前保存全部源文件，结束 CCS 当前调试会话，确认 XDS110 与目标板连接且目标板已供电。烧录任务会先编译，编译成功后再调用 CCS 自带 DSLite 的 load 操作，完成后保持目标运行。此任务未配置源代码断点调试。

任务定义位于 `.vscode/tasks.json`，脚本位于 `tools/`。本机工具路径为 `D:\Ti\ccs2051\ccs`，换电脑后需修改两个脚本的工具路径并安装相同 SDK。构建日志和固件选择记录在 `.build/`，不提交 Git。

当前 CCS 工作区可能仍沿用旧模板工程名，因此 ELF 文件可能仍名为 `blink_led_LP_MSPM0G3507_freertos_ticlang.out`。任务会从 Track 自己的 Debug 目录选择构建固件，不需要手动改文件名。

仅检查下载配置、不连接板子：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\flash.ps1 -ValidateOnly
```

## VS Code 在线调试（XDS110）

已配置 `.vscode/launch.json`，使用 Cortex-Debug、TI OpenOCD 和 Arm GDB；编译仍调用已有 CCS 工具，不更换编译器。调试工具位于 `D:\Ti\vscode-debug`，不上传 Git。

1. 给板子供电并连接 XDS110；结束 CCS 调试，避免下载器被占用。
2. VS Code 打开仓库根目录，按 F5，选择 `Track: XDS110 在线调试（下载并停在 main）`。此操作会先编译，再下载并复位目标。
3. 停在 main 时 ADC 尚未开始采样。再次按 F5，运行约 1 秒后暂停。
4. 在 Run and Debug → WATCH 中添加 `adc0`、`adc1`、`TRACK_THRESHOLD`、`track`。展开数组可观察各路数值。暂停时可修改 `TRACK_THRESHOLD` 的元素，继续运行测试。
5. 在 Debug Console 中也可以输入 `-exec track-values` 一次打印上述变量；输入 `-exec track-threshold 0 547` 临时修改 s1 阈值。下标 0..7 对应 s1..s8，数值范围 0..4095。

阈值在线修改只写 RAM，复位、掉电或重新下载后可能恢复。确定后仍需写回 `Track/Driver/track.h`，并按既有 Flash 参数版本规则更新。ADC 只有在程序运行时才会更新，暂停期间移动黑白底不会产生新采样。

Cortex-Debug 的 Live Watch 已启用（4 Hz），可在其面板中添加上述表达式；运行中读取的数组可能跨越不同采样时刻，精确比较仍以暂停后的值为准。

已验证：编译成功，GDB 能解析四个全局变量，OpenOCD 配置可加载。配置时 XDS110 连接测试失败，尚未完成真实硬件上的断点、变量读取和阈值修改验证。如果 F5 报 `XDS110: failed to connect`，检查供电、USB/SWD连接以及 CCS 是否仍占用探针。

## v0.2.0-autocal · 2026-12-14

配套 [潘多拉主控同版本](https://github.com/Shanking557/RTX5_STM32L475-Pandora-CAR/tree/v0.2.0-autocal)。本版支持车载供电下的八路独立校准，保留原有循迹位图和航向角输出。

停车后将八路探头放在白底，长按潘多拉 KEY0 两秒。WHITE 静止两秒，SWEEP 手动横扫实际黑线八秒。八路均有效才保存，SAVED 表示成功，RETRY S 后显示需重测的通道。PA31 接收校准命令 CA 35，PA28 交替输出常规数据和 AA C1 校准状态帧。

校准算法位于 `Track/Driver/calibration.h`。参数版本为 7，默认阈值按 S1 到 S8 排列为 701、324、262、270、274、308、607、956。板上校准值保存在 Flash 中，不随 Git 备份。换板或擦除参数区后请重新校准。
