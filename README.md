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