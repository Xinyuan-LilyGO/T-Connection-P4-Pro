# RS485 / RS232 双串口通信示例

同时测试板载 RS485、RS232 的发送与接收。两路默认均为 **9600 baud、8N1、无硬件流控**，
启动后各发送一条消息，随后每约 2 秒发送一次，序号逐次递增：

```text
T-Connection-P4-Pro RS485 #1\r\n
T-Connection-P4-Pro RS232 #1\r\n
```

这里的 `\r\n` 表示实际发送的 CR、LF 字节，不发送字符串末尾的 NUL。
程序持续轮询两路 RX，并在 ESP-IDF 控制台打印接口名称、接收长度、ASCII 文本和十六进制数据。
ASCII 视图将非可打印字节显示为 `.`，原始字节以十六进制视图为准。
接收到的数据只打印，不自动回传；两路之间也不转发。

## 硬件与接线

| 接口 | UART | MCU TX | MCU RX | 对端设备 |
| --- | --- | --- | --- | --- |
| RS485 | UART2 | GPIO46 | GPIO47 | USB-RS485 转换器或另一台 RS485 设备 |
| RS232 | UART3 | GPIO48 | GPIO45 | USB-RS232 转换器或另一台 RS232 设备 |

UART0 保留给日志控制台，UART1 保留给 GPS。表中的 GPIO 是 MCU 与板载收发器之间的
信号，外部设备应连接板卡对应的 RS485 / RS232 接口。

- **RS485**：板卡 A 接对端 A，B 接对端 B；按设备要求连接信号参考地。
  不同厂家的 A/B 命名可能相反，无法通信时核对两端定义。
  板载 TD501D485H-A 自动切换方向，不需要配置 DE/RE 或 RTS。
  使用半双工方式交替发送；测试时等板卡消息发送完再从电脑发送短消息。
  总线终端匹配按实际布线配置，长线一般在两端设置 120 Ω 终端，避免重复叠加。
- **RS232**：板卡 TX 接对端 RX，板卡 RX 接对端 TX，GND 接 GND。
  请按信号名称核对接线，DB9 是否需要交叉线取决于两端设备定义。
  无对端时，可短接板卡 **RS232 外部接口的 TX、RX** 做本地回环。
- RS232 使用 RS232 电平，RS485 使用差分信号；两者不能直接互接，也不要把外部接口
  直接连接 USB-TTL 转换器。

## 构建和运行

在已导出 ESP-IDF 5.5.3 环境的项目根目录运行：

```powershell
idf.py -B build/rs485_rs232 -D T_CONNECTION_P4_EXAMPLE=rs485_rs232 build
idf.py -B build/rs485_rs232 -D T_CONNECTION_P4_EXAMPLE=rs485_rs232 -p COM246 flash monitor
```

串口号替换成板卡实际端口。使用 VS Code ESP-IDF 扩展时，将 `.vscode/settings.json`
中的 `tConnectionP4.example` 设置为 `rs485_rs232`，再构建、烧录和打开监视器。
示例调用 `rs485_232_serial.hpp` 的 BSP API，仅初始化串口，不调用整板初始化；
例程默认配置关闭 ESP32-C6 / Wi-Fi 传输依赖。

电脑串口工具打开 USB-RS485 / USB-RS232 转换器对应的端口，设置为 9600、8N1、无流控。
该端口与查看板卡日志的控制台端口不同。

1. 确认电脑每约 2 秒收到对应的 `T-Connection-P4-Pro RS485 #N` / `T-Connection-P4-Pro RS232 #N`。
2. 从电脑发送 `hello\r\n`（选择实际 CRLF 行尾），确认板卡日志出现：

   ```text
   RS485: RX (7 bytes, nonprintable='.'): hello..
   RS485: 68 65 6c 6c 6f 0d 0a
   ```

   RS232 的日志格式相同，标签为 `RS232`。UART 是字节流，同一条消息可能分多次打印，
   多条消息也可能合并打印；一次 `read()` 不表示一个完整协议帧。
3. 可发送十六进制 `00 01 7F FF` 验证二进制接收；RS232 本地回环时，应在 RX 中看到自身
   发出的带序号消息。RS485 需通过对端发送验证接收，不能通过短接 A/B 回环。

## 修改参数

在 `rs485_rs232_main.cpp` 中修改 `kBaudRate`、`kSendIntervalMs` 和 `kWriteTimeoutMs`。
将 `kSendIntervalMs` 设为 `0` 可关闭两路主动发送，仅接收、打印，适合由外部主机控制总线的场景。
校验位、停止位、RX 缓冲区等通过 `bsp::SerialConfig` 修改；两端参数必须一致。

本示例发送普通文本，未实现 Modbus RTU 或其他设备协议。RS485 总线由测试者安排收发时机，
不要让多个节点同时主动发送。`write()` 成功表示 UART 发送完成，不代表对端已经收到；
发送超时可能已有部分字节发出，示例记录错误后等待下一个周期发送新的序号，不立即重发原消息。
持续高速接收或更长报文需要按实际吞吐调整接收处理、日志量和缓冲区。
