# STM32F103 工业 Modbus RTU 采集与控制节点

上位机发送一帧 8 字节的读请求，就能同时取得 LED 状态、电位器原始码、换算电压、环境温湿度和扩展寄存器。写入寄存器 0 可控制板载 LED，再读一次即可核验。SSD1306 在本地显示同一份寄存器快照。

目标板为 **STM32F103C8T6，8 MHz 外部晶振，72 MHz 系统时钟，64 KiB Flash / 20 KiB SRAM**。桌面演示使用 3.3 V CH340 串口。站号为 **1**，串口为 **19200、8 数据位、偶校验、1 停止位（8E1）**。

[接线与首次上板](docs/bringup.md) · [验证记录](docs/verification.md) · [下载带固件的发布包](https://github.com/quinn-07/stm32-modbus-rtu-node/releases/latest)

![由实际 OLED 驱动生成的四行状态页，显示站号 01、LED 关闭、1909、1538 mV、25 °C 和 52%RH](docs/oled-frame.png)

上图是主机测试注入一组样本后，从 SSD1306 驱动的 1024 字节显存还原的画面。实物验收步骤见接线文档。

## 快速运行

1. 按接线表连接 ST-Link、CH340、电位器、DHT11 和 OLED，BOOT0 接低。
2. 用 STM32CubeProgrammer 通过 SWD 烧录发布包中的 `firmware/SensorNode.hex`，勾选写后校验并复位。也可打开 `MDK-ARM/SensorNode.uvprojx` 编译、下载。
3. 关闭占用串口的串口助手，在项目根目录运行以下命令。将 `COM4` 换成 CH340 的实际端口。Linux 可用 `/dev/ttyUSB0`。

```shell
python -m pip install -r tools/requirements.txt
python tools/master.py --port COM4 read
python tools/master.py --port COM4 led on
python tools/master.py --port COM4 smoke
```

`smoke` 依次点亮、熄灭 LED，写入并回读扩展寄存器，再检查对只读地址写入是否返回异常。结束时恢复 LED 和扩展寄存器的初始值。终端会打印请求、响应和电脑端往返耗时。

## 寄存器与报文

表内为报文使用的零基地址。采用 40001 编号的上位机中，地址 0 对应 40001。

| 地址 | 数据 | 单位或范围 | 权限 |
| --- | --- | --- | --- |
| 0x0000 | PC13 板载 LED | 0 灭，1 亮 | 03 读，06 写 |
| 0x0001 | ADC 原始码 | 0–4095 | 03 读 |
| 0x0002 | 电位器电压 | 0–3300 mV，以 3300 mV 为参考 | 03 读 |
| 0x0003 | DHT11 温度 | 整数 °C，本工程适配 0–50 °C 型号 | 03 读 |
| 0x0004 | DHT11 相对湿度 | 整数 %RH | 03 读 |
| 0x0005 | 扩展寄存器 | 0–65535，复位清零 | 03 读，06 写 |

| 用途 | 请求（十六进制） | 预期响应 |
| --- | --- | --- |
| 开灯 | `01 06 00 00 00 01 48 0A` | 原帧回显，PC13 拉低 |
| 关灯 | `01 06 00 00 00 00 89 CA` | 原帧回显，PC13 拉高 |
| 读取全部寄存器 | `01 03 00 00 00 06 C5 C8` | 17 字节，开头为 `01 03 0C` |

寄存器数据按高字节在前编码，CRC-16/Modbus 按低字节在前发送。未知功能、非法地址、非法值分别返回异常码 01、02、03。CRC 错、他站请求及超长帧静默丢弃。地址 0 的合法广播写会执行并保持静默。

## 裸机调度

```mermaid
flowchart LR
    PC["PC / CH340"] --> RX["USART1 + DMA1 CH5"]
    RX --> R["RTU 分帧与 CRC"]
    R -->|"06 写"| REG["regs · 6 个保持寄存器"]
    REG -->|"03 读"| TX["USART1 中断发送"]
    TX --> PC
    REG --> LED["PC13 LED"]
    ADC["ADC1 / PA0"] --> REG
    DHT["DHT11 / PA1 + TIM2"] --> REG
    REG --> OLED["I2C1 / SSD1306"]
```

- **接收与分帧。** DMA 普通模式写入两个 64 字节缓冲区，关闭半传输中断。UART IDLE 在约一个字符的空闲后出现。此时重新挂接 DMA，TIM2 比较通道继续计时，PA10 的 EXTI 只捕获空闲后的第一个起始沿。短停顿继续拼帧，达到 t3.5 后才提交。主循环处理旧缓冲区时，DMA 使用另一块。过载时保留已提交帧并计数。
- **模拟量。** ADC 上电校准，20 ms 发起一次单次转换，中断交付样本。主循环用 `(uint32_t)raw * 3300 / 4095` 同步更新两个寄存器，按整数向下取整。例如 1909 对应 1538 mV。
- **温湿度。** 每 2 s 启动一次采集。PA1 开漏拉低 20 ms 后释放。双边沿中断解码 40 位数据，每个等沿阶段都有 100 μs 定时器超时。校验正确才更新温湿度。首次有效读数前寄存器为 0，之后失败保留上次值，屏幕显示 `STALE`。
- **显示。** 128×64 SSD1306 的四行文本每 200 ms 形成一个快照，I²C 中断发送整屏。传输期间像素缓冲区保持稳定。未收到应答或传输超时会触发重新初始化，间隔 1 s 重试。主循环持续服务串口。

## 构建与测试

**Keil MDK 5** 可直接打开 `MDK-ARM/SensorNode.uvprojx`。本版已使用 Arm Compiler 5.06 编译。目标芯片器件包为 Keil STM32F1xx_DFP。HAL 和 CMSIS 构建所用源码随仓库提供。

**GNU Arm** 构建需要 CMake 3.18 或更新版本、Ninja、`arm-none-eabi-gcc` 和带 nano.specs 的 newlib。确保工具位于 PATH，执行以下命令会生成 ELF、HEX、BIN 和链接映射文件。

```shell
cmake -S . -B build -G Ninja "-DCMAKE_TOOLCHAIN_FILE=gcc/arm-none-eabi.cmake"
cmake --build build
```

**主机测试** 使用 Python 3.9+ 和本机 GCC 或 Clang，无需开发板或 pyserial。测试编译实际的协议、串口分帧与 DHT 驱动代码，并向驱动注入 DMA 和引脚事件。

```shell
python -m unittest discover -s tests -v
```

**CubeMX 再生成** 使用 `SensorNode.ioc` 和 STM32CubeF1 1.8.6。外设初始化位于 `Core/`，业务代码位于 `App/`。`.extSettings` 将业务源码加入 Keil 工程。主程序和串口中断的业务入口均位于 USER CODE 区。TIM2 的 CC1/CC2、EXTI1 和 EXTI10 由应用层直接配置，扩展外设时需保留这些资源。

| 阅读入口 | 负责内容 |
| --- | --- |
| [App/modbus.c](App/modbus.c) | CRC、异常、广播、寄存器访问权限 |
| [App/transport.c](App/transport.c) | DMA 所有权、真实帧间隔、收发恢复 |
| [App/dht11.c](App/dht11.c) | 开漏总线、微秒级超时、采样生命周期 |
| [App/dht_decode.c](App/dht_decode.c) | 位脉宽识别与校验和 |
| [App/oled.c](App/oled.c) | 6×8 字库、状态页、I²C 中断传输 |
| [App/node.c](App/node.c) | ADC、寄存器发布与主循环 |
| [tools/master.py](tools/master.py) | 带 CRC、异常和写回显校验的上位机 |
| [tests](tests) | 生产代码主机回归测试 |

## 资料

芯片资源与时钟限制见 [ST 的 STM32F103C8 资料页](https://www.st.com/en/microcontrollers-microprocessors/stm32f103c8.html)。功能码、异常和 RTU 时序取自 [Modbus Organization 规范](https://www.modbus.org/modbus-specifications)。外设时序参考 [Aosong DHT11 手册](https://media.digikey.com/pdf/Data%20Sheets/Adafruit%20PDFs/DHT11_ProdManual.pdf) 和 [Solomon Systech SSD1306 手册](https://www.digikey.com/htmldatasheets/production/2097726/0/0/1/ssd1306.pdf)。随附组件的来源与许可见 [THIRD_PARTY.md](THIRD_PARTY.md)。
