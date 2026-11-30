# 例程构建

所有例程放在本目录，每个例程有自己的 `CMakeLists.txt` 和 `app_main()`。
支持多级目录，例如 `audio/play_wav/`。

`devices/` 演示 `bsp::get_device().init()` 初始化整板设备，以及通过
`device.l76k()`、`bsp::get_lora_sx1276()` 获取独立设备对象。

多数外设示例通过 `device.hpp` 中的对象 API 按需初始化；输入检测使用 BSP GPIO 接口，继电器示例直接控制 GPIO：

| 例程 | 设备获取与调用 |
| --- | --- |
| `devices` | `bsp::get_device()` → `device.init()` 初始化全部已支持设备 |
| `gps` | `bsp::get_l76k()` → `l76k.init()` / `read()` / `get_diagnostics()` |
| `rs485_rs232` | `bsp::rs485_init()` / `rs232_init()` → `write()` / `read()`，两路每约 2 秒发送消息并打印接收数据 |
| `adc_vc_meter` | `bsp::get_adc()` → `init()` / `read()` / `read_current()`，每约 1 秒打印三路电压和两路电流 |
| `frequency_to_voltage` | 通过 `bsp::get_adc().read_frequency_voltage()` 读取 LM331 的 FIN_VO（GPIO21） |
| `relay_5v` | 使用 `RELAY_PIN`（GPIO36）和 ESP-IDF GPIO 驱动，每 2 秒切换一次继电器，低电平吸合 |
| `input_check` | `bsp::gpio_inputs_init()` / `gpio_input_read()` 检测 OUT3～OUT8，内部下拉，示例执行 30 ms 消抖及每秒汇总打印 |
| `lora` | `bsp::lora_init()` → `SX1276 *` → RadioLib `transmit()` / `startReceive()` / `readData()` |
| `lcd_touch` | `device.display()` / `device.touch()` → `init()`，通过 `display.get_panel()` 绘图 |
| `lvgl_fps_test` | `bsp::get_display().init()` 初始化屏幕，运行 LVGL 官方 benchmark 并输出 FPS |
| `ethernet` | `bsp::get_ethernet()` → `init()`，注册事件后调用 `start()` |
| `sdio_slave` | `bsp::get_esp32c6()` → `init()` / `start_wifi_station()`，联网后使用 SNTP 校时 |

其他设备使用 `auto &` 接收 BSP 引用，LoRa 使用 `SX1276 *` 接收原生驱动指针。
获取操作不会初始化硬件；各设备初始化接口自动完成一次板级 GPIO 初始化。完整 API 见 `components/T_Connection_P4_Pro_bsp/README.md`。

在项目根目录的 `.vscode/settings.json` 中选择要编译的例程：

```json
"tConnectionP4.example": "hello_world"
```

值是相对于 `main/examples/` 的路径，不包含 `main/examples/` 前缀。
保存后使用 VS Code ESP-IDF 扩展的 Build、Flash、Monitor 或 Menuconfig。
构建输出和独立的 `sdkconfig` 保存在 `build/<例程路径>/` 中；例如
`hello_world` 对应 `build/hello_world/`，`audio/play_wav` 对应
`build/audio/play_wav/`。切换例程会切换构建目录，无需清理其他例程。

也可以在已导出 ESP-IDF 5.5.3 环境的终端中显式选择：

```powershell
idf.py -B build/hello_world -D T_CONNECTION_P4_EXAMPLE=hello_world build
idf.py -B build/hello_world -D T_CONNECTION_P4_EXAMPLE=hello_world -p COM246 flash monitor
```

命令行通过 `-D T_CONNECTION_P4_EXAMPLE=...` 选择例程；`settings.json`
中的选择由 VS Code 扩展传入 CMake。省略 `-D` 时，新构建目录默认使用
`hello_world`，已有构建目录保留原选择。同一个构建目录不能切换为另一个例程。

## 添加例程

例如新建 `main/examples/audio/play_wav/`，其中包含 `main.cpp` 和：

```cmake
# main/examples/audio/play_wav/CMakeLists.txt
list(APPEND EXAMPLE_SRCS "${CMAKE_CURRENT_LIST_DIR}/main.cpp")
list(APPEND EXAMPLE_INCLUDE_DIRS "${CMAKE_CURRENT_LIST_DIR}/include")
list(APPEND EXAMPLE_PRIV_REQUIRES esp_timer)
```

仅添加实际存在的 include 目录和需要的组件。C++ 入口使用
`extern "C" void app_main(void)`。然后把 `tConnectionP4.example` 改成
`audio/play_wav` 即可，无需修改顶层构建文件。

可用变量与 T-Panel-P4 的例程约定一致：`EXAMPLE_SRCS`、
`EXAMPLE_INCLUDE_DIRS`、`EXAMPLE_PRIV_REQUIRES`、`EXAMPLE_EMBED_FILES`、
`EXAMPLE_WHOLE_ARCHIVE`；另外支持 `EXAMPLE_REQUIRES` 和
`EXAMPLE_EMBED_TXTFILES`。源码、头文件和内嵌资源使用
`${CMAKE_CURRENT_LIST_DIR}` 构造绝对路径。

例程目录可选文件：

- `idf_component.yml`：ESP-IDF 托管组件依赖；本地依赖路径应使用绝对路径，
  因为清单会复制到构建目录的 `selected_example/main/` 中。
- `sdkconfig.defaults`：覆盖根目录同名文件中的公共默认配置。
- `Kconfig` / `Kconfig.projbuild`：例程专用的配置选项。

公共组件可放在根目录 `components/` 下，按 ESP-IDF 组件规范组织。
根目录的旧 `sdkconfig` 保留；新构建使用 `sdkconfig.defaults` 及例程默认配置。
已生成的例程配置请通过 Menuconfig 修改；修改 defaults 后需清理该例程
构建目录并重新配置，才会重新应用默认值。
