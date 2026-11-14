# IP101 Ethernet example

Build from an ESP-IDF 5.5.3 terminal in the repository root:

```powershell
idf.py -B build/ethernet -DT_CONNECTION_P4_EXAMPLE=ethernet build
idf.py -B build/ethernet -DT_CONNECTION_P4_EXAMPLE=ethernet -p COM246 flash monitor
```

Alternatively select `ethernet` in the existing VS Code `tConnectionP4.example`
setting. The example uses DHCP; connect the RJ45 port to a router or switch
on a network with a DHCP server. A direct PC connection needs a DHCP server
or an application-configured static address.

The example gets the BSP device object with `bsp::get_ethernet()`.
`ethernet.init()` prepares board GPIOs, initializes `esp_netif`, creates or
reuses the default event loop, and creates the P4 MAC, PDL IP101 PHY and Ethernet
netif. The application registers events before calling `ethernet.start()`.
No NVS initialization is required for this path.

```cpp
#include <device.hpp>

auto &ethernet = bsp::get_ethernet(); // Also available as bsp::get_device().ethernet().
ESP_ERROR_CHECK(ethernet.init());
// Register application handlers using ethernet.get_handle() / get_netif().
ESP_ERROR_CHECK(ethernet.start());
```

Expected stages in the log:

1. `IP101 ready`: driver installed; cable/IP not required yet.
2. `Driver started`: asynchronous link detection is running.
3. `Link up`: speed, duplex and MAC are printed; DHCP can begin.
4. `IPv4 ready`: IP, subnet mask and gateway are printed. Start network
   services from application task logic after this event.

Unplugging the cable should report `Link down`; reconnecting should report
link-up and another IP event without recreating the driver. No DHCP timeout
is imposed, so a link without a DHCP server continues waiting.

## Board wiring

- PHY address 1, MDC GPIO31, MDIO GPIO52, reset GPIO51.
- RMII: CLK GPIO50, TXEN GPIO49, TXD0 GPIO34, TXD1 GPIO35,
  RXD0 GPIO29, RXD1 GPIO30, CRS_DV GPIO28.
- The schematic connects IP101's 50M_CLKO to its 50M_CLKI and P4 GPIO50;
  the MAC uses external clock input. The PHY has a 25 MHz crystal.
- GPIO35 is also defined as the board boot input. `ethernet.init()` initializes
  board GPIOs before the driver; do not use GPIO35 as a button or reconfigure it while
  Ethernet is active. Follow the actual board assembly/jumper configuration.

## Lifecycle and other applications

The BSP owns all Ethernet objects. Serialize lifecycle calls in a normal task;
do not call them from the default event-loop handlers or an ISR. Handle queries
are borrowed and must not race teardown. Use `esp_eth_ioctl()` for MAC/link
properties and `esp_netif` APIs for IP/DNS configuration. For a static IPv4
address, stop the netif DHCP client and set IP/DNS before `ethernet.start()`.

To restart while retaining configuration, call `ethernet.stop()` then `ethernet.start()`.
To release resources, finish socket/HTTP/MQTT activity, unregister application
handlers that use the handles, then call `ethernet.deinit()`. Initialize again with
`ethernet.init()` as needed. Keep the shared default event loop and network stack
alive until all network users are finished. After a lifecycle error, teardown
before reinitializing; report cleanup errors rather than treating the PHY as
physically powered down.

## Hardware checks

- Boot without a cable: initialization/start should succeed and wait for link.
- Connect to DHCP LAN: verify negotiated speed/duplex and IP/gateway/mask.
- Ping the printed IP from another host on that LAN.
- Unplug/replug: verify disconnect and recovery without reset.
- In an application task, exercise stop/start and deinit/init/start, including
  the no-cable case; unregister/re-register application handlers around deinit.

Compilation and host mocks cannot verify board clocks, PHY straps, actual
DHCP exchanges or traffic. These checks require the physical board.
