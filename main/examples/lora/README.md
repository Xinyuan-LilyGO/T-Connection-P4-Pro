# SX1276 每秒发送 / BOOT 切换接收示例

使用 `jgromes__radiolib`（组件清单：`jgromes/radiolib` 7.7.1），通过
`components/T_Connection_P4_Pro_bsp/include/radiolib_esp_idf_hal.hpp`
将 RadioLib 的 GPIO、SPI 和时间接口转接到 ESP-IDF。
示例由 BSP 管理 SPI、ESP-IDF HAL 和 RadioLib `SX1276` 的生命周期，
通过 `bsp::get_lora_sx1276()` 获取原生 `SX1276 *`，直接调用 RadioLib 的全部
公开 API。`device.hpp` 和单独的 `lora.hpp` 均可用于访问这组接口。

## 初始化与原生 RadioLib 接口

```cpp
#include <lora.hpp>

bsp::LoraConfig config; // 868 MHz / BW125 / SF7 / CR4/5 / 20 dBm
ESP_ERROR_CHECK(bsp::lora_init(config));
SX1276 *lora_sx1276 = bsp::get_lora_sx1276();
// 整板初始化后，也可通过 bsp::get_device().lora_sx1276() 获取同一指针。

const char message[] = "Hello LoRa";
const int16_t status = lora_sx1276->transmit(
    reinterpret_cast<const uint8_t *>(message), sizeof(message) - 1);
const esp_err_t hal_error = bsp::lora_get_hal_error();
if (status == RADIOLIB_ERR_NONE && hal_error == ESP_OK) {
    // 本地发送完成，不代表收到对端确认。
}

// 完成业务操作后释放 BSP 资源；此后不能再使用 lora_sx1276。
ESP_ERROR_CHECK(bsp::lora_deinit());
lora_sx1276 = nullptr;
```

- BSP 的 `lora_init()` / `lora_deinit()` / `lora_get_hal_error()` 返回 `esp_err_t`。
- RadioLib 方法返回原生结果，常见为 `int16_t`；检查 `RADIOLIB_ERR_NONE` 等
  RadioLib 常量，不能把它们交给 `ESP_ERROR_CHECK()` 或 `esp_err_to_name()`。
  RSSI、SNR、包长等查询按 RadioLib 各方法的返回类型使用。
- HAL 的 GPIO/SPI 方法返回 `void`，RadioLib 状态无法完整表达 ESP-IDF 传输错误。
  直接调用后还应检查 `bsp::lora_get_hal_error()`；错误保持到 HAL 重新初始化。
- 指针在首次初始化成功前、初始化失败时及开始释放后为 `nullptr`。不自动初始化；
  不要复制或删除底层驱动、Module、HAL 或 SPI 总线。释放后必须重新获取指针。
- `LoraConfig` 仅用于第一次初始化。重复 `lora_init()` 或整板 `device.init()`
  不会覆盖原生 API 已修改的频率、调制方式和收发模式。需要修改时直接调用
  `setFrequency()`、`setSpreadingFactor()`、`begin()`、`beginFSK()` 等 API；
  要重新应用 BSP 启动配置，先停止业务调用并释放，再重新初始化。

`startReceive()`、`readData()`、`getPacketLength()`、`getRSSI()`、`getSNR()`、
`setPacketReceivedAction()` 等均直接通过指针调用。示例用 DIO0/RxDone 轮询，
确认有包后进入 standby，读取包和指标，再显式 `startReceive()` 恢复连续接收。
CRC 和损坏包头分别返回 `RADIOLIB_ERR_CRC_MISMATCH`、
`RADIOLIB_ERR_LORA_HEADER_DAMAGED`；错误包也会读取并清除 IRQ，然后恢复接收。

所有原生调用和 BSP 生命周期调用须在任务中串行执行。若使用 RadioLib 中断
回调，回调只通知任务处理，避免在 ISR 内执行 SPI、收发或释放。释放前停止
业务调用及回调；BSP 会解除其 GPIO 中断注册，并在中断/SPI 资源释放失败时
保留私有对象供再次 `lora_deinit()`，此时获取接口仍返回 `nullptr`。

这次接口调整移除了 `Sx1276Device`、`LoraPacket` 及 BSP 的
`send()` / `receive()` / `start_receive()` 等收发封装。
旧代码的 `auto &radio = ...`、`radio.init()`、`radio.send()` 应迁移为
`bsp::lora_init()`、`SX1276 *radio = ...`、`radio->transmit()` 等原生调用。

## 参数

| 参数 | 设置 |
| --- | --- |
| 芯片 | SX1276 |
| 频率 | 868 MHz |
| 带宽 | 125 kHz |
| 扩频因子 | SF7 |
| 编码率 | 4/5（RadioLib 参数为 `5`） |
| 发射功率 | 20 dBm（PA_BOOST） |
| 过流保护阈值 | 140 mA，适配 20 dBm 发射 |
| 同步字 | 0x12，私有网络 |
| 前导码 | 8 symbols |
| 包头 / CRC | 显式包头 / 开启 |
| 发送周期 | 1000 ms |

接收端应使用相同的频率、带宽、SF、CR、同步字、包头和 CRC 设置。

## 接线

使用 BSP 的 `LORA_SX1276_*` 引脚定义：

| SX1276 信号 | ESP32-P4 GPIO |
| --- | --- |
| MISO | 4 |
| MOSI | 5 |
| SCLK | 6 |
| NSS / CS | 7 |
| NRST | 8 |
| DIO0 / TxDone / RxDone | 3（`LORA_SX1276_DIO2_PIN`） |
| BOOT 按键 | 35（`ESP32P4_BOOT_PIN`），按下为低电平 |

本例按 SX1276 的 DIO0 语义使用 GPIO3，轮询检测发送完成和收到数据。
SX1276 不使用 BUSY，GPIO2 不参与本例；实际模块的 DIO0 必须接到 GPIO3。
当前板级 Module 的 DIO1 为未连接；依赖 DIO1 或其他未接出信号的 RadioLib
功能需要额外硬件接线及 Module 配置。公开全部 API 不改变这些硬件限制。

## 构建与运行

在已加载 ESP-IDF 环境的项目根目录执行：

```powershell
idf.py -B build/lora -D T_CONNECTION_P4_EXAMPLE=lora build
idf.py -B build/lora -D T_CONNECTION_P4_EXAMPLE=lora -p COM246 flash monitor
```

串口号按实际设备修改。使用 VS Code ESP-IDF 插件时，将
`.vscode/settings.json` 的 `tConnectionP4.example` 设为 `lora`。

本例的 `sdkconfig.defaults` 关闭 Wi-Fi Remote 和 ESP-Hosted。
ESP-Hosted 默认 SPI 配置会在 `app_main()` 前占用 SPI2，以及与 LoRa 重叠的
GPIO6/7/8，导致 `SPI bus already initialized`。本例独占该 SPI 总线。
若构建目录中已有旧配置，新增 defaults 不会覆盖已保存的 `y`：先执行
`idf.py -B build/lora menuconfig`，关闭 `Component config` 下的
`Wi-Fi Remote -> Enable Wi-Fi Remote component` 和
`Enable ESP-Hosted component`，保存后重新构建烧录。
也可以执行 `idf.py -B build/lora fullclean`，再按上述命令重新构建，
由默认配置生成新的 `build/lora/sdkconfig`。
BSP 初始化会检查 ESP-Hosted 的全双工 SPI 传输是否占用 SPI2，冲突时返回错误，
不会释放其他组件持有的 SPI 总线。
若要同时使用 C6 联网与 LoRa，应将 ESP-Hosted 配置为本板 C6 的 SDIO 接线
（GPIO14–19、复位 GPIO24），可参考 `main/examples/sdio_slave/sdkconfig.defaults`。

初始化成功后立即发送第一包，之后每秒启动一次发送，发送时间包含在周期内。
载荷为 `T-Connection-P4-Pro LoRa #1` 等递增序号文本，不发送结尾的 NUL 字符。
日志包含包序号、字节数及发送结果。主循环用 `xTaskDelayUntil()` 每 10 ms
扫描 BOOT 和接收状态；发送阻塞期间会在当前发送结束后继续扫描。

按下 BOOT 并保持至少 30 ms（软件消抖）后，停止定时发送，调用
`lora_sx1276->startReceive()` 进入持续接收模式。频率、带宽、SF、CR、同步字、前导码、
包头和 CRC 配置均保持一致。若正处于发送中，建议按住 BOOT 约 200 ms，
以覆盖当前包发送和消抖时间。

收到数据后打印包序号、长度、RSSI、SNR、文本及十六进制内容。CRC 或包头
错误的数据包会丢弃并打印 RadioLib 原生错误码，随后继续接收。
切换为接收后保持接收，再次按 BOOT 不切回发送；复位后恢复默认发送模式。

若发送超时超过周期，则跳过错过的周期，避免连续补发；HAL 错误会记录 ESP-IDF
错误名称并停止示例，RadioLib 发送超时会记录原生错误码并继续下个周期。
