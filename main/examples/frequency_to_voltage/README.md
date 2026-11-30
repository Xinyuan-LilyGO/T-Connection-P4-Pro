# LM331 频率转电压读取示例

本例程通过 BSP 读取 LM331 的 `FIN_VO` 输出。`FIN_VO` 接 ESP32-P4
`GPIO21`（ADC1 channel 5），每秒打印一次经过 ADC 校准和 16 次平均采样的电压。
这个电压是 LM331 根据输入频率产生的模拟电压，不是 GPIO 数字电平。

日志中的字段含义：

- `voltage`：GPIO21 实际测得的 FIN_VO 电压，单位 V；
- `ADC`：校准后的 GPIO21 电压，单位 mV；
- `raw`：12 位 ADC 原始平均值；
- `clipped=yes`：至少一个采样达到 ADC 满量程，应检查输入电压和量程。

BSP 接口为 `bsp::AdcDevice::read_frequency_voltage()`，返回
`bsp::AdcFrequencyVoltageReading`。它直接报告 GPIO21 电压，不套用其他
ADC 输入的 147/47 电阻分压比例，也不按 160 Ω 换算电流。

GPIO21 在 BSP 中按 `FIN_VO_PIN` 配置为 ADC 输入；不要再把它当作普通数字输出使用。
在连接或修改硬件前，先确认 FIN_VO 电压不会超过 ESP32-P4 ADC 输入范围；若 LM331
输出可能超过该范围，应先增加分压或调整 LM331 的比例电阻。`AGND` 与 ESP32 的
模拟地连接应可靠，输入频率信号和 LM331 输出也应共用正确的模拟参考地。

## 构建和运行

在已导出 ESP-IDF 5.5.3 环境的项目根目录运行：

```powershell
idf.py -B build/frequency_to_voltage -D T_CONNECTION_P4_EXAMPLE=frequency_to_voltage build
idf.py -B build/frequency_to_voltage -D T_CONNECTION_P4_EXAMPLE=frequency_to_voltage -p COM246 flash monitor
```

串口号按实际设备修改。修改 `frequency_to_voltage_main.cpp` 中的 `kSamples` 或
`kLogIntervalMs` 可调整平均采样次数和日志周期。
