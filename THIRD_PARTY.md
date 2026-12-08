# 第三方组件

| 位置 | 来源与许可文件 |
| --- | --- |
| `Drivers/STM32F1xx_HAL_Driver/` | STMicroelectronics STM32CubeF1 1.8.6 选用的 HAL 与 LL 文件，保留上游文件头和 [驱动许可](Drivers/STM32F1xx_HAL_Driver/LICENSE.txt) |
| `Drivers/CMSIS/Include/` | Arm CMSIS-Core 包，见 [CMSIS 许可](Drivers/CMSIS/LICENSE.txt) |
| `Drivers/CMSIS/Device/ST/STM32F1xx/`、两种启动汇编及 system 源文件 | ST 官方 STM32F1 设备支持，见 [设备组件许可](Drivers/CMSIS/Device/ST/STM32F1xx/LICENSE.txt) |
| `Core/`、`MDK-ARM/` 初始化和工程骨架 | STM32CubeMX 6.14.1 生成。保留生成器文件头和 [STM32CubeF1 软件包条款](Drivers/Package_license.md) |
| `tools/requirements.txt` | 上板主机工具通过 pip 安装 pyserial 3.5，见 [pyserial 许可](https://github.com/pyserial/pyserial/blob/master/LICENSE.txt) |

业务模块、测试夹具、命令行工具和 6×8 字形在本工程内实现。GNU 与 Keil 编译器作为构建工具使用。上游软件包可从 [STMicroelectronics/STM32CubeF1](https://github.com/STMicroelectronics/STM32CubeF1) 获取。
