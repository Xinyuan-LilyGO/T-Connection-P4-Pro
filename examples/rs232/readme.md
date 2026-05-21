大多数RS232通信只用到最基本的三根线就能工作：TXD（发送）、RXD（接收）和GND（信号地）。以下是这两种方式的连接对照表：

| 连接方式 | 适用场景       | 一端 (DB9公头/DTE) | 另一端 (DB9公头/DTE) |
| -------- | -------------- | ------------------ | -------------------- |
| 交叉线   | MCU-MCU，PC-PC | TXD                | RXD                  |
| 交叉线   | MCU-MCU，PC-PC | RXD                | TXD                  |
| 交叉线   | MCU-MCU，PC-PC | SGND               | SGND                 |
| 直连线   | PC-MCU         | RXD                | RXD                  |
| 直连线   | PC-MCU         | TXD                | TXD                  |
| 直连线   | PC-MCU         | SGND               | SGND                 |