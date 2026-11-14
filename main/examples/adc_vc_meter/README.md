# ADC 电压、电流日志示例

通过 `bsp::get_adc()` 按需初始化 ADC，循环读取三路电压、两路电流，每约 1 秒
通过 `ESP_LOGI` 打印一组数据。每路连续采样 16 次，经 BSP 的 eFuse 曲线校准后取平均。
不调用整板 `device.init()`，无需启动 LCD、GPS、LoRa 或网络。

| 输入 | GPIO | 日志测量值 | 换算 |
| --- | --- | --- | --- |
| ADC1 | 54 | 外部输入电压，V | ADC 电压 × 147 / 47 |
| ADC2 | 53 | 外部输入电压，V | ADC 电压 × 147 / 47 |
| ADC3 | 20 | 外部输入电压，V | ADC 电压 × 147 / 47 |
| ADC5 | 22 | 输入电流，mA | ADC 电压（mV）/ 160 Ω |
| ADC6 | 23 | 输入电流，mA | ADC 电压（mV）/ 160 Ω |

这里的 ADC1～ADC6 是板上的输入编号，不是 ESP32-P4 的 ADC 单元编号。
ADC4 定义为 GPIO13，不支持 ADC，示例跳过该路。BSP 初始化会对此打印警告。

每行同时打印 ADC 引脚电压（mV）、平均原始值 `raw`、满量程标志 `clipped`。
`clipped=yes` 表示至少一个样本达到 ADC 数字满量程，无法保证该读数有效；
`clipped=no` 也不能证明模拟前端未饱和。有效量程和精度仍受 ADC、模拟前端和电阻误差限制。
电流值不扣除 4 mA，也不裁剪到 4～20 mA；640 mV 对应 4 mA，3200 mV 对应 20 mA。

日志格式示意（数值仅供说明）：

```text
I (...) adc_vc_meter: ADC1 GPIO54: voltage=5.001 V (ADC=1599 mV, raw=2000, clipped=no)
I (...) adc_vc_meter: ADC5 GPIO22: current=4.000 mA (ADC=640 mV, raw=800, clipped=no)
```

单路读取失败时打印通道和错误名，继续读取其他通道，下一轮重试；失败时不打印旧测量值。
初始化失败时打印错误、尝试释放 ADC 后退出示例。

在已经导出 ESP-IDF 5.5.3 环境的项目根目录运行：

```powershell
idf.py -B build/adc_vc_meter -D T_CONNECTION_P4_EXAMPLE=adc_vc_meter build
idf.py -B build/adc_vc_meter -D T_CONNECTION_P4_EXAMPLE=adc_vc_meter -p COM246 flash monitor
```

串口号按实际设备修改。使用 VS Code ESP-IDF 扩展时，将 `.vscode/settings.json`
中的 `tConnectionP4.example` 设置为 `adc_vc_meter`，再构建、烧录并打开串口监视器。

采样次数和日志间隔分别在 `adc_vc_meter_main.cpp` 的 `kSamples`、`kLogIntervalMs`
中调整。采样次数支持 1～256；各路按顺序采样，日志不表示同步采样波形。
