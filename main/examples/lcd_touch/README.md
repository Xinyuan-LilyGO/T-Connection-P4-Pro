# LCD 五色条纹与 CST226SE 触摸例程

通过 `bsp::get_device()` 获取整板对象，使用 `device.display()`、
`device.touch()` 获取 LCD 和触摸对象。调用 `display.init()` 初始化 ST7796
屏幕，并沿逻辑 +Y 方向显示红、绿、蓝、白、黑五条色带。
原生屏幕为 222×480，色带按当前旋转后的逻辑宽高绘制。条纹通过 RGB888 帧缓冲绘制，
保持显示，不轮换颜色。

在 `lcd_touch_main.cpp` 中将 `kRotation` 改为
`bsp::DisplayRotation::deg0/deg90/deg180/deg270` 可选择顺时针旋转角度。
当前设为 90°；0/180° 的逻辑尺寸为 222×480，90/270° 为 480×222。
例程通过 `display.width()/height()` 获取逻辑尺寸，再以小块 RGB888 数据调用
`display.draw_bitmap()`，由 BSP 映射到固定的原生帧缓冲。
五色条沿逻辑 +Y 方向排列；横屏时物理画面显示为竖条。

在 VS Code 的 `.vscode/settings.json` 中设置
`"tConnectionP4.example": "lcd_touch"`，或在已导出 ESP-IDF 环境的终端执行：

```powershell
idf.py -B build/lcd_touch -D T_CONNECTION_P4_EXAMPLE=lcd_touch build
idf.py -B build/lcd_touch -D T_CONNECTION_P4_EXAMPLE=lcd_touch -p COM246 flash monitor
```

本例的 defaults 已启用显示帧缓冲所需的 PSRAM。

设备对象的最小用法如下。`display.init()` 自动完成板级 GPIO 初始化，
`get_panel()` 返回 BSP 持有的原生面板句柄，供 ESP-IDF 的诊断接口使用。
需要旋转的像素通过 `display.draw_bitmap()` 提交，原生绘图接口会绕过旋转。
本例仅初始化 LCD 和触摸；源码中的 I2C 扫描在 `touch.init()` 前执行。

```cpp
#include <device.hpp>

auto &device = bsp::get_device();
auto &display = device.display();
auto &touch = device.touch();
ESP_ERROR_CHECK(display.init());
auto panel = display.get_panel();
ESP_ERROR_CHECK(touch.init());
```

LCD ID 读取默认跳过：ESP-IDF 5.5.3 的 DSI 接收 FIFO 等待没有软件超时，
屏幕不返回数据时会卡住主任务并触发看门狗，触摸扫描也无法执行。
如需单独调试 LCD 读回，可在 Menuconfig 的 `T-Connection-P4-Pro BSP`
中启用 `CONFIG_T_CONNECTION_P4_LCD_READ_ID`；该选项仍使用 SDK 的阻塞
读取，只适用于确认能够应答的屏幕，正常显示与触摸测试保持关闭。

屏幕绘制后，例程先独立扫描触摸 I2C 总线，确认 `0x5A` 应答后再调用
`touch.init()` 初始化 CST226SE（原厂驱动中的
`cst226se_fuc` 协议组），使用 I2C0、SDA27、SCL12、地址 `0x5A`、
RST26 和低电平有效的 INT39（以 BSP `pins.hpp` 为准）。启动日志打印固件类型、
项目 ID、固件版本和触摸分辨率；型号校验使用固件类型 `0x00A8`。

扫描函数 `scanTouchI2c()` 位于例程 `lcd_touch_main.cpp` 内，先执行触摸
复位和启动延时，再创建临时 I2C0 总线。探测使用 100 kHz，扫描 7 位地址
`0x08`～`0x77`，打印启动时 SDA/SCL/RST/INT 电平、所有应答地址及
`0x5A` 的 ACK/NACK 结果。扫描结束释放临时总线，再由 BSP 创建驱动总线。

完整扫描未发现 `0x5A` 时返回 `ESP_ERR_NOT_FOUND`；探测发生总线错误时
立即停止扫描，打印错误码、SDA/SCL/INT 电平，并明确提示剩余地址尚未
测试。探测只发送地址，不向其他应答设备发送触摸命令。扫描失败时跳过
触摸初始化；扫描或触摸初始化失败均保留色条显示并结束主任务，避免断言
重启打断诊断日志。

主任务约每 10 ms 检查 INT，在有新报点时读取并确认数据，打印触点数量、
触点 ID、随屏幕旋转的逻辑坐标、原始强度及 `DOWN/MOVE` / `UP` 状态。
每条触点记录（包括抬手）在打印前调用 `display.native_to_logical(x, y)`；
当前模块报点按原生 222×480 像素坐标处理，转换不进行缩放。
90/270° 时日志坐标范围为 X=0～479、Y=0～221；0/180° 时为
X=0～221、Y=0～479。转换失败时打印原始坐标及错误码，不将其作为逻辑坐标打印。
根据此面板的实际操作记录，没有前序屏幕触点的空帧（`has_touch=true`、
`fingers=0 records=0` 且无按键记录）在本例中映射为屏幕**底部中央 Home 按钮**，打印：

```text
lcd_touch: Home button (bottom center): triggered
```

屏幕触摸后的首个零触点帧仍打印 `Touch released: no active contacts`，避免将
普通抬手识别为 Home。空帧没有坐标和按键状态，因此只记录触发事件；仅凭空帧
无法完全区分 Home 与额外的释放帧，此映射是本例的面板约定，BSP 原始报点语义不变。
无新数据或读取失败时保留前序触摸状态，不生成 Home 事件；持续读取错误最多每秒
打印一次警告。坐标旋转在示例的打印环节完成，BSP `touch.read()` 仍返回原始报点。

触摸对象通过 BSP 的 `device.hpp` 获取；总线与设备由 BSP
管理，调用须在任务中串行执行。`touch.read()` 返回 `ESP_ERR_NOT_FINISHED`
表示没有新报点，应保留上一次状态；返回成功且 `has_touch` 为真才更新触摸
状态。需要停止时先结束读取，再调用 `touch.deinit()`。
