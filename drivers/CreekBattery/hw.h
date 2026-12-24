/*
 * Redmi 15 4G (creek, SM6225) battery hardware: QUP0 SE1 I2C with the TI BQ28Z610 fuel gauge (0x55).
 * The Southchip SC6601 charger / Type-C (0x61 / 0x62 / 0x63) is owned by CreekOtg.sys and by the
 * firmware: this driver only READS SC6601 @ 0x61 for diagnostics and never writes it.
 * GENI/GCC/TLMM definitions are the ones validated on hardware by TopazBattery (same SoC, same SE).
 */
#pragma once

/* ---- TLMM ---------------------------------------------------------------- */
#define TLMM_BASE            0x00400000ULL
#define TLMM_TILE_WEST       0x00100000ULL
#define TLMM_PIN_STRIDE      0x1000
#define TLMM_PIN_PA(tile, pin) (TLMM_BASE + (tile) + (ULONGLONG)(pin) * TLMM_PIN_STRIDE)
#define TLMM_CTL             0x0      /* pull[1:0] func[5:2] drv[8:6] oe[9] */
#define TLMM_IO              0x4      /* in[0] out[1] */
#define TLMM_PULL_NONE       0
#define TLMM_DRV_MA(ma)      (((ma) / 2) - 1)
#define TLMM_CTL_FUNC(ctl)   (((ctl) >> 2) & 0xF)

/*
 * XPU / TrustZone: touching the TLMM registers of GPIO 71 or GPIO 105 from Windows resets the SoC.
 * Only GPIO 4 / GPIO 5 (QUP0_SE1) are ever mapped; TlmmPinMap() refuses the forbidden pins as well.
 */
#define TLMM_PIN_FORBIDDEN(pin)  ((pin) == 71 || (pin) == 105)

/* ---- GCC ----------------------------------------------------------------- */
#define GCC_BASE             0x01400000ULL
#define GCC_APCS_VOTE_REG    0x7900C
#define GCC_QUP0_VOTE_BITS   ((1u << 6) | (1u << 7) | (1u << 8) | (1u << 9) | (1u << 11)) /* m/s ahb, core, core2x, s1 */
#define GCC_QUP0_S1_CBCR     0x1F274
#define GCC_QUP0_S1_RCG      0x1F278
#define GCC_RCG_PERF_DFSR(l) (0x1C + 4 * (l))   /* QUP RCGs run in DFS mode */
#define GCC_CBCR_CLK_OFF     (1u << 31)

/* ---- QUPv3 GENI SE1 (I2C) ------------------------------------------------ */
#define QUP0_SE1_BASE        0x04A84000ULL
#define GENI_SE_SIZE         0x4000
#define QUP1_PIN_SDA         4
#define QUP1_PIN_SCL         5
#define QUP1_FUNC            1

#define GENI_FORCE_DEFAULT_REG   0x20
#define GENI_OUTPUT_CTRL         0x24
#define GENI_CGC_CTRL            0x28
#define SE_GENI_STATUS           0x40
#define GENI_SER_M_CLK_CFG       0x48
#define GENI_FW_REVISION_RO      0x68
#define SE_GENI_CLK_SEL          0x7C
#define SE_GENI_BYTE_GRAN        0x254
#define SE_GENI_DMA_MODE_EN      0x258
#define SE_GENI_TX_PACKING_CFG0  0x260
#define SE_GENI_TX_PACKING_CFG1  0x264
#define SE_I2C_TX_TRANS_LEN      0x26C
#define SE_I2C_RX_TRANS_LEN      0x270
#define SE_I2C_SCL_COUNTERS      0x278
#define SE_GENI_RX_PACKING_CFG0  0x284
#define SE_GENI_RX_PACKING_CFG1  0x288
#define SE_GENI_M_CMD0           0x600
#define SE_GENI_M_CMD_CTRL_REG   0x604
#define SE_GENI_M_IRQ_STATUS     0x610
#define SE_GENI_M_IRQ_EN         0x614
#define SE_GENI_M_IRQ_CLEAR      0x618
#define SE_GENI_S_IRQ_CLEAR      0x648
#define SE_GENI_TX_FIFOn         0x700
#define SE_GENI_RX_FIFOn         0x780
#define SE_GENI_TX_FIFO_STATUS   0x800
#define SE_GENI_RX_FIFO_STATUS   0x804
#define SE_GENI_RX_WATERMARK_REG 0x810
#define SE_GENI_RX_RFR_WATERMARK_REG 0x814
#define SE_DMA_TX_IRQ_CLR        0xC44
#define SE_DMA_RX_IRQ_CLR        0xD44
#define SE_GSI_EVENT_EN          0xE18
#define SE_IRQ_EN                0xE1C
#define SE_HW_PARAM_0            0xE24

#define GENI_PROTO_I2C           3
#define M_GENI_CMD_ACTIVE        (1u << 0)
#define M_GENI_CMD_ABORT         (1u << 1)
#define M_GENI_CMD_CANCEL        (1u << 2)
#define M_CMD_DONE_EN            (1u << 0)
#define M_CMD_CANCEL_EN          (1u << 4)
#define M_GP_IRQ_1_EN            (1u << 10)  /* NACK */
#define M_I2C_ERR_MASK           ((1u << 1) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 10) | (1u << 12) | (1u << 13))
#define M_RX_FIFO_WATERMARK_EN   (1u << 26)
#define M_RX_FIFO_LAST_EN        (1u << 27)
#define TX_FIFO_WC_MASK          0x0FFFFFFFu
#define RX_FIFO_WC_MASK          0x01FFFFFFu
#define I2C_OP_WRITE             0x1
#define I2C_OP_READ              0x2
#define M_OPCODE_SHIFT           27
#define I2C_STOP_STRETCH         (1u << 2)
#define I2C_SLV_ADDR_SHIFT       9
/* 400 kHz from 19.2 MHz (geni_i2c_clk_map) */
#define I2C_400K_CLK_DIV         2
#define I2C_400K_T_HIGH          5
#define I2C_400K_T_LOW           12
#define I2C_400K_T_CYCLE         24

/*
 * CreekOtg.sys drives the very same serial engine.  Both drivers take this named kernel event
 * (auto-reset, so it behaves as a mutex) around every I2C transaction.  If the other driver does
 * not use it, nothing is lost: it is then simply never contended.
 */
#define I2C_BUS_LOCK_NAME        L"\\BaseNamedObjects\\CreekQup0Se1BusLock"
#define I2C_BUS_LOCK_TIMEOUT_MS  200
#define I2C_BUS_IDLE_SPINS       5000       /* x 1 us: wait for a foreign command to finish */

/* ---- TI BQ28Z610 fuel gauge (SBS, 16-bit little endian words) ------------- */
#define GAUGE_ADDR               0x55
#define SBS_TEMPERATURE          0x06      /* 0.1 K */
#define SBS_VOLTAGE              0x08      /* mV */
#define SBS_BATTERY_STATUS       0x0A      /* bit6 DSG, bit5 FC */
#define SBS_CURRENT              0x0C      /* signed mA, + charging */
#define SBS_REMAINING_CAPACITY   0x10      /* mAh */
#define SBS_FULL_CHARGE_CAPACITY 0x12      /* mAh */
#define SBS_CYCLE_COUNT          0x2A
#define SBS_RSOC                 0x2C      /* 0..100 % */
#define SBS_STATUS_FC            (1u << 5)
#define SBS_STATUS_DSG           (1u << 6)

/* On-line / charging decision thresholds (from the BQ28Z610 only) */
#define CHG_CURRENT_THRESH_MA    20

/* ---- Southchip SC6601 sub-PMIC @ 0x61: READ ONLY, diagnostics ------------- */
#define SC6601_DIAG_ADDR         0x61
#define SC6601_DIAG_FIRST_REG    0x00
#define SC6601_DIAG_LAST_REG     0x0F

/* ---- battery pack (creek: Si/C, 7000 mAh design, 3.89 V nominal) ---------- */
#define BATT_DESIGN_MAH          7000
#define BATT_NOMINAL_MV          3890
#define BATT_FULL_MV_MIN         4450
#define BATT_FULL_MV_MAX         4500
#define BATT_FCC_MIN_MAH         1000      /* below: gauge value is not trusted */
#define BATT_FCC_MAX_MAH         9000      /* above: gauge value is not trusted */
#define BATT_VOLT_MIN_MV         2500
#define BATT_VOLT_MAX_MV         5000
