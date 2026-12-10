# SCD41 / MQ-137 预留接口

> 状态：**2026-12-08 代码已预留并编译通过；SCD41、ADS1115、MQ-137 均未实机接入验证。**
> 没有接传感器时，固件只打印“未接入”，不会伪造 CO₂、氨气或新鲜度数据。

## 一、预留资源

| 设备 | 地址/引脚 | 说明 |
|---|---|---|
| SCD40 / SCD41 | I²C `0x62`，SDA=GPIO8，SCL=GPIO18 | 3.3V 供电，读 CO₂ |
| ADS1115 | I²C `0x48`，ADDR 接 GND | 3.3V 供电，A0 读 MQ-137 |
| MQ-137 加热控制 | GPIO21 → MOSFET 栅极 | 高电平开，默认低电平关 |
| MQ-137 模拟输出 | AOUT → 分压 → ADS1115 A0 | 代码假设 RL=10k、分压比 3:1 |

共享 I²C 由 `components/i2c_bus` 统一加锁，BME690 与辅助传感器不会并发打断总线。

## 二、SCD41 / SCD40 接线

```text
SCD41 VDD  -> 3.3V
SCD41 GND  -> GND
SCD41 SDA  -> GPIO8
SCD41 SCL  -> GPIO18
```

- SCD40 和 SCD41 的 I²C 地址通常都是 `0x62`；
- 不要接 5V；
- 上电后固件会探测串口号并验证 CRC；
- 首次测量约 5 秒后出数；
- 如果 SCD41 模块自带 I²C 上拉，先确认是否与 BME690 扩展板的 4.7k 上拉并联过多。

## 三、MQ-137 + ADS1115 接线

### 3.1 加热回路

```text
5V ── MQ-137 加热丝/模块 VCC
             │
             ▼
        N-MOSFET 漏极
        N-MOSFET 源极 ── GND
GPIO21 ──100Ω── N-MOSFET 栅极
                 │
               10kΩ
                 │
                GND
```

- MQ-137 加热丝是 5V 负载，不能直接接 ESP32 GPIO；
- MOSFET 选逻辑电平 N 沟道管，例如 AO3400；
- 建议 5V 电源至少 2A，与 ESP32 共地；
- 如果购买的是带比较器的 4 脚模块，可以把模块 VCC 接 5V、模块 GND 经 MOSFET 做低边开关，AOUT 仍接分压；
- 如果购买的是裸管 6 脚版本，按引脚定义接 H-H 加热丝，A/B 作为敏感电阻输出。

### 3.2 模拟分压

代码使用 ADS1115 的 ±2.048V PGA。MQ-137 输出可能到 5V，因此必须分压：

```text
MQ-137 AOUT ── 1MΩ ──┬── ADS1115 A0
                     │
                   500kΩ
                     │
                    GND
```

分压比约 **3:1**，5V 输出变成约 1.67V，落在 ADS1115 的安全输入范围内。A0 到 GND 可以加 100nF 滤波电容。

- 代码默认 `BOARD_MQ137_LOAD_RESISTOR_KOHM=10.0`；
- 如果你买的是模块，模块上的负载电阻可能不是 10k，换算 Rs 前要按实际值修改 `board_pins.h`；
- MQ-137 的 Rs 是相对特征，不是直接 ppm，不能把 Rs 当作已标定氨气浓度。

## 四、自动探测和预热

`services_init()` 会启动 `aux_gas` 任务，每秒轮询：

- SCD41：未接入时每 10 秒重试；
- ADS1115：未接入时每 10 秒重试；
- ADS1115 探测成功后，默认自动打开 MQ-137 加热；
- MQ-137 预热时间默认 180 秒；
- 预热完成后才把 `mq137.valid` 置为 true。

如果还没接 MOSFET/加热丝，先把：

`machine_olfaction_system/components/mq137/include/mq137.h`

中的 `MQ137_AUTO_HEAT_ON_PROBE` 改为 `0`，再编译。

## 五、串口预期日志

未接传感器时：

```text
SCD41: 0x62 未接入或读取失败: ESP_ERR_NOT_FOUND
mq137: ADS1115 未接入或读取失败: ESP_ERR_NOT_FOUND
AUX: SCD41=N/A CO2=0 ppm | ADS1115=N/A MQ137=N/A ...
```

接上 SCD41 后：

```text
SCD41: SCD40/41 已连接: serial=...
SCD41: 周期测量已启动，约 5 s 后首次读数
AUX: SCD41=OK CO2=... ppm ...
```

接上 ADS1115/MQ-137 后：

```text
mq137: ADS1115 已连接: 0x48, MQ-137 -> AIN0
mq137: MQ-137 加热 ON
mq137: MQ-137 自动加热已开启: 请确认外部 MOSFET 和 5V 加热丝已接好
AUX: ... ADS1115=OK MQ137=OK raw=... V=... Rs=... kΩ
```

## 六、代码接口

`services.h` 新增：

```c
typedef struct {
    scd41_data_t scd41;
    mq137_data_t mq137;
} aux_gas_data_t;

void aux_gas_get(aux_gas_data_t *out);
const char *aux_gas_status_text(void);
```

当前**还没有把 CO₂/MQ-137 放进 240×240 UI 页面**，先从串口日志和 `aux_gas_get()` 验证数据。确认硬件稳定后，再接传感器页、BLE JSON 和 Modbus 寄存器。

## 七、首次接入验收顺序

1. 只接 SCD41 的 3.3V/GND/SDA/SCL，确认日志出现 `SCD40/41 已连接`；
2. 断开 MQ-137，只接 ADS1115，确认 `ADS1115 已连接`；
3. 接 MQ-137 加热 MOSFET，先断开加热丝，确认 GPIO21 默认低；
4. 接加热丝，确认 5V 电流和 MOSFET 温度正常；
5. 等待 180 秒预热，确认 `MQ137=OK`；
6. 用干净空气和已知氨源做趋势测试，不要直接拿读数当 ppm；
7. 最后再把 CO₂ 和 MQ-137 加入 UI/上位机/Modbus。

