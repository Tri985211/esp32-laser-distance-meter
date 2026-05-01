# 📏 ESP32-C3 激光测距仪

基于 ESP32-C3 + VL53L0X + SSD1306 OLED 的实时激光测距仪。

**功能**: 实时测量并显示距离（30mm–2000mm），带进度条可视化。

<p align="center">
  <i>OLED 屏幕显示效果</i><br>
  <code>DISTANCE METER</code><br>
  <code>1270 mm</code><br>
  <code>[████████████     ]</code><br>
  <code>Status: OK  #42</code>
</p>

---

## 🛠 硬件清单

| 组件 | 型号/规格 | 数量 | 参考价格 |
|------|-----------|------|----------|
| 主控板 | ESP32-C3 开发板 (USB-Serial/JTAG) | 1 | ¥15-25 |
| 激光传感器 | GY-VL53L0X ToF 测距模块 | 1 | ¥8-15 |
| OLED 屏幕 | SSD1306 128×64 I2C (0.96寸) | 1 | ¥6-10 |
| 杜邦线 | 母对母 10cm | 8根 | ¥2 |
| 面包板 | 400孔 | 1 | ¥3 |
| USB 数据线 | USB-A to USB-C | 1 | - |

**总成本**: 约 ¥35-55

> ⚠️ VL53L0X 模块常见型号: **GY-VL53L0X**。XSHUT 引脚必须连接，不能悬空！

---

## 🔌 接线图

```
        ESP32-C3                     VL53L0X                   SSD1306
    ┌──────────────┐          ┌─────────────────┐       ┌──────────────┐
    │              │          │                 │       │              │
    │  3.3V ───────┼──────────┼── VIN ──────────┼───────┼── VCC        │
    │   GND ───────┼──────────┼── GND ──────────┼───────┼── GND        │
    │  GPIO4 ──────┼──────────┼── SDA ──────────┼───────┼── SDA        │
    │  GPIO5 ──────┼──────────┼── SCL ──────────┼───────┼── SCL        │
    │  GPIO6 ──────┼──────────┼── XSHUT         │       │              │
    │              │          │                 │       │              │
    └──────────────┘          └─────────────────┘       └──────────────┘
```

**接线表**:

| ESP32-C3 | VL53L0X | SSD1306 |
|----------|---------|---------|
| 3.3V | VIN | VCC |
| GND | GND | GND |
| GPIO4 (SDA) | SDA | SDA |
| GPIO5 (SCL) | SCL | SCL |
| GPIO6 | XSHUT | — |

> **关键**: XSHUT 必须接到 GPIO6，不可悬空。代码通过 GPIO6 控制 VL53L0X 的上电复位时序。

---

## 🚀 快速开始

### 前置要求

1. **ESP-IDF v5.0+** (推荐 v6.x)
   ```bash
   # 安装 ESP-IDF (Linux/macOS/WSL)
   git clone --recursive https://github.com/espressif/esp-idf.git
   cd esp-idf && ./install.sh esp32c3
   ```

2. **Python 3.8+** 和 esptool
   ```bash
   pip install esptool
   ```

### 编译 & 烧录

```bash
# 1. 克隆仓库
git clone https://github.com/Tri985211/esp32-laser-distance-meter.git
cd esp32-laser-distance-meter

# 2. 激活 ESP-IDF 环境
source ~/esp/esp-idf/export.sh

# 3. 设置目标芯片
idf.py set-target esp32c3

# 4. 编译
idf.py build

# 5. 烧录 (将 COM3 替换为你的端口，Linux 上如 /dev/ttyUSB0)
python -m esptool --chip esp32c3 -p COM3 -b 460800 \
  --before default-reset --after hard-reset write-flash \
  --flash-mode dio --flash-size 2MB --flash-freq 80m \
  0x0 build/bootloader/bootloader.bin \
  0x8000 build/partition_table/partition-table.bin \
  0x10000 build/laser-distance-display.bin
```

> 💡 烧录后 OLED 屏幕会自动显示测距结果。上电即工作，无需其他操作。

---

## 📂 项目结构

```
esp32-laser-distance-meter/
├── README.md                      ← 本文件
├── CMakeLists.txt                 ← 项目级 CMake 配置
├── sdkconfig.defaults             ← ESP-IDF 默认配置
├── main/
│   ├── CMakeLists.txt             ← main 组件 CMake
│   └── main.c                    ← 主程序 (OLED 显示 + 主循环)
├── components/
│   └── vl53l0x/
│       ├── CMakeLists.txt
│       ├── vl53l0x.c              ← VL53L0X 驱动 (移植自 Pololu 库)
│       └── include/
│           └── vl53l0x.h          ← VL53L0X 驱动头文件
└── docs/
    └── images/
```

---

## 🧠 软件架构

### 整体流程

```
上电
  │
  ▼
bootloader (ESP-IDF 第二阶段引导)
  │
  ▼
app_main()
  │
  ├─► GPIO6 释放 XSHUT (VL53L0X 上电复位)
  │
  ├─► I2C 总线初始化 (GPIO4=SDA, GPIO5=SCL, 400kHz)
  │
  ├─► I2C 设备扫描 (打印所有在线设备地址)
  │
  ├─► VL53L0X 初始化
  │   ├─ DataInit (基础寄存器配置 + 2.8V I/O 模式)
  │   ├─ StaticInit (设备识别 + SPAD 信息读取)
  │   ├─ 参考 SPAD 配置 (SPAD 映射表设置)
  │   ├─ 加载 Tuning Settings (80+ 个校准寄存器)
  │   ├─ 时序预算设置 (150ms ≈ 2m 量程)
  │   ├─ VHV 校准 (VCSEL 电压校准)
  │   └─ Phase 校准 (相位校准)
  │
  ├─► SSD1306 OLED 初始化
  │   ├─ I2C 面板 IO 创建
  │   └─ SSD1306 面板配置 (128×64, 1bpp)
  │
  └─► 主循环 (每 200ms)
      ├─ 启动单次测距
      ├─ 等待测量完成 (中断状态轮询)
      ├─ 读取 16-bit 距离值
      ├─ 帧缓冲绘制:
      │   ├─ 标题 "DISTANCE METER"
      │   ├─ 分隔线
      │   ├─ 距离数值 (mm 或 m)
      │   ├─ 进度条 (比例可视化)
      │   ├─ 状态行 "Status: OK"
      │   └─ 计数序号
      └─ 刷新 OLED
```

### I2C 地址分配

| 设备 | 地址 |
|------|------|
| VL53L0X | 0x29 |
| SSD1306 | 0x3C |

---

## 🖥 OLED 显示实现

### 显示原理

SSD1306 是 128×64 像素的单色 OLED 驱动芯片，通过 I2C 接口控制。显示屏不直接支持"写文字"——所有内容都需要自己画。

本项目的显示系统分为三层：

```
  应用层 (main.c)
  ├── 距离数值、状态文字、进度条
        │
        ▼
  帧缓冲层 (framebuffer)
  ├── 1024 字节 (128×64 / 8)
  ├── 1 bit = 1 像素
  ├── fb_set_pixel(x, y, on)   ← 设置单个像素
  ├── fb_draw_char(x, y, c)    ← 用 5×7 点阵字库画字符
  ├── fb_draw_text(x, y, str)  ← 画字符串
  └── fb_clear()                ← 清屏
        │
        ▼
  硬件驱动层 (ESP-IDF LCD 框架)
  ├── esp_lcd_panel_io_i2c  ← I2C 通信
  ├── esp_lcd_panel_ssd1306 ← SSD1306 命令
  └── esp_lcd_panel_draw_bitmap ← 整帧刷新
```

### 字符显示：5×7 点阵字库

每个 ASCII 字符用 5 列 × 7 行的点阵表示。例如字母 "A":

```
列: 0  1  2  3  4
   [ ][ ][ ][ ][■]  行0
   [ ][ ][ ][■][ ]  行1
   [ ][ ][■][ ][ ]  行2
   [ ][■][ ][ ][ ]  行3
   [■][ ][ ][ ][ ]  行4
   [■][■][■][■][■]  行5
   [■][ ][ ][ ][■]  行6

→ 字库数据: {0x7E, 0x11, 0x11, 0x11, 0x7E}
   每列一个字节，bit0=行0 ... bit6=行6
```

项目内嵌了完整的 ASCII 32-126（95个字符）的 5×7 点阵字库，约 500 字节，无需外部字体文件。

### 帧缓冲格式

```
framebuffer[1024] = 128 列 × 8 页 (每页 = 8 行)

  列0  列1  列2  ...  列127
  ┌────┬────┬────┬───┬────┐
0 │ B0 │ B0 │ B0 │   │ B0 │  ← 页0 (行0-7)
  ├────┼────┼────┼───┼────┤
1 │ B1 │ B1 │ B1 │   │ B1 │  ← 页1 (行8-15)
  ├────┼────┼────┼───┼────┤
  │ .. │ .. │ .. │   │ .. │
  ├────┼────┼────┼───┼────┤
7 │ B7 │ B7 │ B7 │   │ B7 │  ← 页7 (行56-63)
  └────┴────┴────┴───┴────┘

像素 (x, y) 的地址:
  byte_index = x + (y / 8) * 128
  bit_index  = y % 8
```

> 这种"列优先"的布局是 SSD1306 的硬件要求，与常见的"行优先"不同。

### 显示布局

```
┌──────────────────────────────────┐ y=0
│ DISTANCE METER                   │    ← 标题 (5×7 点阵)
├──────────────────────────────────┤ y=9
│                                  │    ← 分隔线 (水平线)
│ 1270 mm                          │    ← 距离数值 (大号)
│                                  │
│ [████████████████         ]      │ y=34   ← 进度条 (0-2m 比例)
│                                  │
│ Status: OK                       │ y=44   ← 状态
│                                  │
│                            #156  │ y=56   ← 计数序号
└──────────────────────────────────┘ y=63
```

进度条的计算：
```c
bar_len = (range_mm * 118) / 2000;  // 按比例缩放到 118 像素宽
```

---

## 📡 VL53L0X 驱动说明

### 传感器工作原理

VL53L0X 是 ST 微电子的 **ToF (Time-of-Flight)** 激光测距传感器：

```
    VCSEL 激光发射器              目标物体
    ┌─────────┐                 ┌─────┐
    │ 发射红外 │  ───────────→  │     │
    │   激光   │  ←───────────  │     │
    │ 接收光子 │   反射光返回    └─────┘
    └─────────┘
         │
         ▼
    SPAD 阵列 (单光子雪崩二极管)
         │
         ▼
    光子飞行时间 → 距离 = 光速 × 时间 / 2
```

### 驱动移植来源

VL53L0X 的初始化包含复杂的校准序列（SPAD 校准、VHV 校准、Phase 校准），手写极易出错。本项目的驱动移植自 **Pololu vl53l0x-arduino** 库（GitHub: pololu/vl53l0x-arduino），该库是 Arduino 社区广泛使用、经过充分验证的 VL53L0X 驱动。

### 关键初始化步骤

| 步骤 | 功能 | 失败后果 |
|------|------|----------|
| DataInit | 基础寄存器配置、2.8V I/O 模式 | 传感器无响应 |
| getSpadInfo | SPAD 阵列校准（内部 0x83 轮询） | 接收器不工作 |
| setReferenceSPADs | 配置参考 SPAD 映射表 | 测量噪声大 |
| loadTuningSettings | 加载 80+ 校准寄存器 | 精度差、量程短 |
| VHV Calibration | VCSEL 激光器电压校准 | 无法发射激光 |
| Phase Calibration | 相位校准 | 距离偏移 |
| Timing Budget | 设置 150ms 时序预算 | 量程 < 30cm |

### 时序预算与量程

| 时序预算 | 编码值 | 理论量程 | 实际量程 |
|----------|--------|----------|----------|
| 33ms | 0x02D8 | ~1.2m | ~0.8m |
| 100ms | 0x04A3 | ~1.8m | ~1.2m |
| 150ms | 0x04E7 | ~2.0m | ~1.3m |
| 200ms | 0x05A3 | ~2.0m | ~1.5m |

> 实际量程受环境光、目标反射率影响。白色目标在室内照明下效果最佳。

---

## 🔧 常见问题

### Q: OLED 不显示？
- 检查 I2C 接线（SDA/SCL 是否反了？VCC/GND 是否接对？）
- 查看串口日志：烧录后 115200 baud 监听，找 `SSD1306 OLED initialized` 确认初始化成功
- I2C 地址 0x3C 是否正确（部分 OLED 模块是 0x3D）

### Q: 一直显示 "No Signal"？
- 检查 XSHUT 是否接到 GPIO6
- 查看串口日志是否出现 `VL53L0X found (ID=0xEE)`
- 如果 Model ID 不是 0xEE，可能是 I2C 接线或模块问题
- 如果出现 `Meas timeout`，检查物体是否在有效量程内

### Q: 测距不准？
- VL53L0X 精度约 ±3%（室内条件）
- 确保传感器前方无遮挡（模块上的小玻璃窗不能被挡住）
- 避免强光直射传感器

### Q: 如何修改量程？
编辑 `components/vl53l0x/vl53l0x.c` 第 ~290 行附近：
```c
set_measurement_timing_budget(150000);  /* 单位：微秒 */
```
增大数字 → 更远量程，减小 → 更快响应。

### Q: 编译失败？
- 确认 ESP-IDF 版本 ≥ v5.0
- 确认已执行 `idf.py set-target esp32c3`
- Windows 用户：路径中不能有空格或中文

---

## 📊 性能参数

| 参数 | 数值 |
|------|------|
| 量程 | 30mm – 1270mm |
| 精度 | ±3% |
| 更新率 | ~5 Hz |
| 显示分辨率 | 128×64 像素 |
| I2C 频率 | 400 kHz |
| 功耗 | ~50mA @ 3.3V |
| 固件大小 | ~176KB |

---

## 📝 开发日志

- **2026-05-01**: 完成项目。解决了 VL53L0X XSHUT 悬空、寄存器地址错误、SSD1306 bpp 配置缺失、时序预算计算等关键问题。移植 Pololu Arduino 驱动至 ESP-IDF C 环境。

---

## 📄 许可证

MIT License

---

## 🙏 致谢

- [Pololu vl53l0x-arduino](https://github.com/pololu/vl53l0x-arduino) — VL53L0X 驱动参考实现
- [Espressif ESP-IDF](https://github.com/espressif/esp-idf) — ESP32 开发框架
