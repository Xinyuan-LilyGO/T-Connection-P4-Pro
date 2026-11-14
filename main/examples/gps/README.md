# L76K GPS 串口读取例程

通过 `auto &l76k = bsp::get_l76k()` 获取设备对象，再调用 `l76k.init()`
初始化 UART1：MCU RX=GPIO10、TX=GPIO11、默认
9600 bps、8N1、无硬件流控，4096 字节接收环形缓冲。引脚来自 BSP `pins.hpp`。
例程持续调用 BSP `l76k.read()` 读取串口，每约 5 秒打印全部已解析数据，
模块尚未定位时也会输出状态：

- RMC：UTC 日期/时间及有效标志、定位有效标志、状态、模式、经纬度、速度（节和 km/h）、航向。
- GGA：UTC、定位质量、参与定位的卫星数、经纬度、海拔、大地水准面差和 HDOP。
- GSA：各星座的模式、定位类型（1=未定位、2=2D、3=3D）、系统 ID、参与定位的卫星 ID、PDOP/HDOP/VDOP。
- GSV：各星座的可见卫星总数，以及每颗已解析卫星的 ID、仰角、方位角、C/N0（dB-Hz）。
- VTG：有效标志、模式、航向、速度（节和 km/h）。
- GLL：UTC、有效标志和经纬度。
- ZDA：UTC 日期/时间及有效标志。

尚未收到的报文会标记 `not received`，GSV 未收到完整分组时标记
`no complete group received`；例程不会自动开启模块未输出的报文。
`nan` 表示该字段没有有效数值。`satellites_used` 是参与定位的卫星数，
`satellites_visible` 是可见卫星数，两者含义不同。
`GPS snapshot` 中 `new_records` 表示本轮相较上轮新增的解析记录数，
为 0 时本轮显示的是旧快照；各类报文分别保留最新记录，并非同一定位时刻。

模块需已供电。BSP 在打开 UART 前将 WUP GPIO9 配置为高电平输出，
等待至少 100 ms；这与同板 PlatformIO 工程的 `gps_l76k.ino` 和工厂程序
`gps_l76k_init()` 一致。`l76k.deinit()` 保持 WUP 高电平，不自动进入休眠。
对象的 `init()` 会先完成板级 GPIO 初始化，无需手动调用 `gpio_init()`。
GPIO 初始化首次成功后不再重复配置，后续对象初始化不会拉低 GPS WUP。

板级参考来源：同级目录 `T-Connection-P4-Pro-platfromio` 中
`T-Connection-P4-Pro-Host/examples/gps_l76k/gps_l76k.ino` 第 11～15 行，
以及 `examples/factory/factory.ino` 的 `gps_l76k_init()`。

```powershell
idf.py -B build/gps -D T_CONNECTION_P4_EXAMPLE=gps build
idf.py -B build/gps -D T_CONNECTION_P4_EXAMPLE=gps -p COM246 flash monitor
```

也可将 `.vscode/settings.json` 中 `tConnectionP4.example` 设置为 `gps`。

业务代码最小用法：

```cpp
#include <device.hpp>
#include <esp_check.h>

auto &l76k = bsp::get_l76k(); // 也可使用 bsp::get_device().l76k()
ESP_ERROR_CHECK(l76k.init());
static bsp::GpsData data; // Contains satellite arrays: avoid small task stacks.
for (;;) {
    const esp_err_t error = l76k.read(data, 1000);
    if (error == ESP_ERR_TIMEOUT) continue;
    ESP_ERROR_CHECK(error);
    if (data.rmc.valid) {
        // data.rmc.position.latitude_deg / longitude_deg
        // data.rmc.utc, data.rmc.date, data.rmc.speed_kmh
    }
}
// After stopping the polling loop: ESP_ERROR_CHECK(l76k.deinit());
```

`ESP_OK` 表示收到新的已校验支持报文，定位状态仍须检查 `rmc.valid` 或
`gga.valid`。每类记录独立保留最新值，不能假定所有字段同时更新。超时和
错误不改调用者输出；串口无响应时需要应用处理旧快照的过期状态。
所有 GPS 接口在任务中串行调用，BSP 不创建后台任务。

## 没有定位日志时的诊断

例程每约 5 秒打印一次 `RX diagnostics`，即使 `l76k.read()` 超时也会输出。
这些计数从本次初始化起累计，并附带最近接收块前 32 字节的可打印文本及
十六进制值；`RX_level` 只是采样时刻的电平，不能单凭 0/1 判断是否有活动。
`WUP_level` 是唤醒引脚的电平回读，正常初始化后应为 1。
出现格式拒绝或不支持的报文后，会额外打印 `Latest malformed NMEA` 或
`Latest unsupported NMEA`，保留整条原始报文（含校验和）。这些是最近的
历史拒绝记录，后续正常接收不会清除；应结合累计计数是否继续增长判断。

| 现象 | 排查方向 |
| --- | --- |
| `bytes=0` | UART 没有读到字节，检查模块供电、RESET/WAKE_UP 状态、MCU RX 与模块 TX 的连接和实际波特率 |
| `bytes` 增长，`checksum_ok=0` | 查看原始数据；乱码通常与波特率/信号有关，也可能输出非 NMEA 协议 |
| `checksum_ok` 增长，`published=0` | 已有正确 NMEA 帧，查看 `malformed`、`unsupported` 和原始报文，排查格式/解析兼容性 |
| `published` 增长，但无 RMC/GGA 日志 | 收到了其他支持报文，检查模块是否关闭了 RMC/GGA 输出 |
| 有 RMC/GGA，`fix=0` | 串口及解析已工作，再排查天线、环境及首次定位时间 |

可在业务代码中调用 `l76k.get_diagnostics()` 获取相同信息，不额外消费
串口数据。未定位通常也有无定位 NMEA 输出，不能用搜星解释完全没有字节。

以 `gps_main.cpp` 中实际传给 `l76k.init()` 的配置为准；若显式赋值 115200，
仅修改 `pins.hpp` 的 `GPS_BAUDRATE` 宏不会改变这次初始化的速率。
两个字段都为 115200 只配置本机 UART，不会向仍在 9600 的模块发送切换命令。

切换至 115200（4800/9600/19200/38400/57600/115200 均支持）：

```cpp
ESP_ERROR_CHECK(l76k.set_baudrate(115200, 2000));
```

此函数在旧速率发送 PCAS01，等待 TX 排空后切换本机串口，并在剩余超时内
等待新速率下的有效 NMEA 报文；无需先取得卫星定位。验证成功所消耗的记录
仍保存在驱动快照中，下一次成功读取会一并返回。验证超时时本机保持目标
速率；`l76k.baudrate()` 返回本机速率，不是模块状态证明。
模块原有速率必须已知，接口不自动扫描速率，也不写 Flash 保存配置。

可以在初始化时切换：`l76k.init({9600, 115200})`。
若 MCU 单独复位而模块仍在 115200，则应使用
`l76k.init({115200, 115200})`。`l76k.deinit()` 不会恢复模块速率。
初始化过程中切换失败会释放 UART，但模块可能已经切到新速率；应查明
实际速率再重试。默认例程保留 9600，运行时切换的调用在源码注释中。

驱动与串口适配层的初始化不会探测硬件身份；默认 `l76k.init()` 成功表示
本地 UART 准备完成，实际通信由读取结果或波特率验证确认。
