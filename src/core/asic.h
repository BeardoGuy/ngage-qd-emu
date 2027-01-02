/* N-GAGE-QD-emu: the N-Gage's Nokia ASIC (memory controller and peripherals).
 *
 * Only registers whose address and role are established are modelled.
 * Every other access inside a device window is reported through
 * ng_bus_unhandled(), so strict mode stops on it with the PC.
 *
 * Provenance tags, as in machine.c:
 *   [ROM]  read from the ROM's own code (bootstrap or kernel variant)
 *   [HYP]  working hypothesis
 *   [CAL]  value to be measured on hardware */
#ifndef NG_ASIC_H
#define NG_ASIC_H

#include "arm920t.h"
#include "bus.h"
#include "cell.h"
#include "mmc.h"
#include "simcard.h"
#include "tone.h"

/* [ROM] Physical windows, from the bootstrap's memory-map table. The
 * kernel maps the peripheral window at virtual 0x58000000 (its register
 * accessors add their offset to 0x58000000). */
#define NG_MEMCTL_PA   0x08000000u
#define NG_MEMCTL_SIZE 0x00001000u
#define NG_PERIPH_PA   0x0C000000u
#define NG_PERIPH_SIZE 0x00200000u

/* The first 64 KB of the peripheral window, PA 0x0C000000. [ROM] The
 * bootstrap copies code to 0x0C004748 and runs it there with the
 * instruction cache off (while it retunes the memory interface), and the
 * abort handlers keep state at 0x0C0047DC. [DEV] A phone's data reads
 * show 2 KB of RAM at +4000, repeated through +4000-+7FFF and again at
 * +C000-+FFFF, and all ones at +0000-+3FFF and +8000-+BFFF. [ROM] The
 * kernel calls Thumb code at +0CF4-+0F38 there (a table at flash
 * 0x2CD9B0, chosen by the chip revision): [HYP] an on-chip ROM that data
 * reads cannot see. Its contents are unknown, so the emulator stops on
 * any access to it. */
#define NG_ISRAM_PA   0x0C000000u
#define NG_ISRAM_SIZE 0x00010000u /* the whole window */
#define NG_SRAM_SIZE  0x00000800u /* the RAM in it */

/* Kernel debug-text port (see asic.c). */
/* Trace port [HYP]: 64 KB per channel, kernel virtual 0x58200000 +
 * (channel << 16); the debug text port is its top channels. */
#define NG_TRACE_PA     0x0D000000u
#define NG_TRACE_SIZE   (NG_DBGPORT_PA - NG_TRACE_PA)
#define NG_DBGPORT_PA   0x0DE00000u
#define NG_DBGPORT_SIZE 0x00200000u
#define NG_DBGPORT_LINE 256

/* DSP memory as the ARM sees it (see asic.c). */
#define NG_DSPMEM_PA   0x0C010000u
#define NG_DSPMEM_SIZE 0x000F0000u
/* MCU-DSP shared memory (see asic.c). */
#define NG_MDI_PA   0x0C100000u
#define NG_MDI_SIZE 0x00020000u
#define NG_REGS_PA  0x0C120000u /* the register part of the window */

#define NG_INTC_BANKS   3 /* 3 x 32 sources */
#define NG_TIMERS       6
#define NG_IRQ_GROUPS   7
#define NG_FBUS_REGS    0x40 /* 0x150500..0x15057F, 16-bit registers */
#define NG_PLAIN_REGS   192  /* room for asic.c's plain_regs table */
#define NG_DPLLS        3
#define NG_SIM_REGS     16 /* 0x150800..0x15081F, 16-bit */
#define NG_DMA_CHANNELS 7  /* 0x120300..0x1204BF, see asic.c */
#define NG_DMA_REGS     16 /* 32-bit registers per channel */

typedef struct NgTimer
{
    u32 mode, served, prescaler, counter, reload, pre_left;
    u64 frac; /* CPU-cycle remainder before the timer's input tick */
} NgTimer;

typedef struct NgAsic
{
    NgBus *bus;
    ArmCpu *cpu;
    u32 memctl[NG_MEMCTL_SIZE / 4];
    u8 sram[NG_SRAM_SIZE]; /* on-chip RAM, see above */
    u8 dspmem[NG_DSPMEM_SIZE];
    u8 mdi[NG_MDI_SIZE];
    /* Interrupt controller: per bank, the IRQ and FIQ enable masks and
     * the level of each source. */
    u32 irq_enable[NG_INTC_BANKS];
    u32 fiq_enable[NG_INTC_BANKS];
    u32 source[NG_INTC_BANKS];
    u32 level[NG_INTC_BANKS]; /* sources held by interrupt groups, see asic.c */
    NgTimer timer[NG_TIMERS];
    u32 clock;                      /* 0x120014/+18 clock control pair */
    u32 clk_ctrl;                   /* 0x120004 */
    u32 clk_ack;                    /* 0x120020, see asic.c */
    char dbg_line[NG_DBGPORT_LINE]; /* debug-port message being built */
    int dbg_len;
    u32 trace_writes;         /* writes to the trace port */
    u32 clk_08;               /* 0x120008 */
    u32 clk_34, clk_38;       /* 0x120034 / 0x120038 */
    u32 dpll[NG_DPLLS];       /* 0x148000, 0x149000, 0x14A000 */
    u32 cpu_hz;               /* CPU clock the DPLL gives */
    u64 dpll_lock_at;         /* cycle the CPU DPLL locks; 0: none pending */
    u32 dpll_hz;              /* its frequency once locked */
    u32 plain[NG_PLAIN_REGS]; /* storage registers, see asic.c */
    /* Display interface at 0x121200, see asic.c. */
    u32 lcd_cfg, lcd_ctrl, lcd_data;
    u64 lcd_words;                      /* data words sent, for the log */
    u16 *lcd_fb;                        /* panel picture (XRGB4444 or RGB565) */
    u32 lcd_pixels;                     /* pixels in lcd_fb */
    int lcd_bits;                       /* 12 or 16 per model */
    u16 lcd_x0, lcd_x1, lcd_y0, lcd_y1; /* the panel's write window, inclusive */
    u16 lcd_x, lcd_y;                   /* next pixel the panel writes */
    u8 lcd_param;                       /* parameter bytes since the command */
    u8 lcd_cmd;                         /* last panel command */
    u8 lcd_rh29;                        /* RH-29 DCS command framing seen */
    u8 lcd_args[8];                     /* DCS parameter bytes */
    u8 lcd_madctl;                      /* DCS 0x36 scan directions */
    u8 lcd_colmod;                      /* DCS 0x3A pixel format (3 or 5) */
    u32 lcd_state;                      /* DCS power/display state */
    u8 lcd_read_idx;                    /* RH-29 panel read-back byte index */
    /* DMA controller at 0x120060 and 0x120300, see asic.c. */
    u32 dma_cfg; /* 0x120060: 4 bits per channel */
    u32 dma_reg[NG_DMA_CHANNELS][NG_DMA_REGS];
    u64 dma_done_at[NG_DMA_CHANNELS];  /* cycle a running transfer ends; 0: idle */
    u64 dma_group_at[NG_DMA_CHANNELS]; /* when the next group runs */
    u32 dma_group_cyc[NG_DMA_CHANNELS];/* CPU cycles one group takes */
    u8 dma_card_wait[NG_DMA_CHANNELS]; /* waits for the card's data port */
    /* Serial bus to the companion chips at 0x150420, see asic.c. */
    u16 sbus_len, sbus_cmd, sbus_data, sbus_data_hi;
    u32 sbus_regs[0x200]; /* by register address */
    u16 reg_150004;
    u64 now; /* CPU cycle the timers are advanced to */
    /* 32 kHz frame counter at 0x150112-0x150116, see asic.c. */
    u16 frame_count, frame_reload, frames, frame_cmp;
    /* GENIO ports A and B at 0x150200, see asic.c. */
    u16 genio_latch[2], genio_dir[2], genio_cfg[2], genio_in[2];
    u16 genio_ctl, genio_drive, genio_line;             /* 0x150200, MBUS 0x15021C, 0x15021E */
    u16 mbus[3];                                        /* MBUS 0x150220, 0x150222, 0x150238 */
    u16 grp_pend[NG_IRQ_GROUPS], grp_en[NG_IRQ_GROUPS]; /* second-level interrupt groups, see asic.c */
    u16 setclr;                                         /* 0x150030 / 0x150032 */
    u16 setclr2;                                        /* 0x150034 / 0x150036 */
    u16 clkmode;                                        /* 0x150002, see asic.c */
    u16 fbus[NG_FBUS_REGS];                             /* FBUS serial port, see asic.c */
    u64 frame_frac;
    u64 clock32k;   /* 32768 Hz ticks since reset */
    u64 uem_wd_end; /* clock32k tick the UEM's watchdog runs out at, see asic.c */
    int power_off;  /* the watchdog ran out: the UEM switched the phone off */
    u64 rtc_start;  /* UEM real-time clock at reset, in seconds; see asic.c */
    u16 adc_sel;    /* UEM ADC control (channel), see asic.c */
    int is_rh29;        /* RH-29 (QD) hardware profile: keypad, LCD, no ADSP/FM/USB/IR */
    /* Keypad and the pin ports D and E it is wired to, see asic.c. */
    u32 keys;           /* NG_KEY_BIT mask of the keys held */
    u16 port_data[2];   /* 0x150400, 0x15040C: output data */
    u8 port_mode[2][4]; /* the set/clear registers +2, +4, +8, +A */
    u16 kp_low;         /* key lines that read low at the last update */
    /* General-purpose pins at 0x120C00, see asic.c. */
    u32 gpio_out, gpio_input, gpio_in, gpio_cfg; /* gpio_input: 1 = input */
    /* Stand-in for the audio DSP on the serial port at 0x150500, see asic.c. */
    u8 uart_rx[16];            /* receive FIFO */
    u8 uart_rx_wp, uart_rx_rp; /* its write and read positions */
    u64 uart_tx_done_at;       /* cycle the transmit FIFO has emptied; 0: idle */
    u8 adsp_out[512];          /* bytes on their way from the audio DSP */
    u16 adsp_out_len, adsp_out_pos;
    u64 adsp_byte_at; /* cycle the next of them arrives; 0: none */
    u64 adsp_boot_at; /* cycle the audio DSP has started; 0: not due */
    u8 adsp_in[300];  /* frame coming from the phone */
    u16 adsp_in_len;
    u8 adsp_on, adsp_seq, adsp_sync;
    /* Stand-in for the Bluetooth (LPRF) chip on serial bus device 5, see asic.c. */
    u16 lprf_ctrl, lprf_status, lprf_reason, lprf_hdr;
    u64 lprf_reset_at, lprf_wake_at;
    u8 lprf_out[300], lprf_in[300];
    u16 lprf_in_len, lprf_out_len, lprf_out_pos;
    /* Stand-in for the DSP's side of the MDI mailboxes, see asic.c. */
    u64 dsp_hello_at; /* cycle of the DSP's first message; 0: none due */
    u32 dsp_m2d_msgs; /* MCU-to-DSP messages taken */
    /* DevSound's sample stream to the UPP_WD2 DSP (resource 0xE8, asic.c).
     * On RH-29 there is no separate ADSP: all tones and samples go through
     * the UPP_WD2's internal DSP to the UEM's DAC. */
    u8 pcm_open, pcm_run, pcm_asked;
    u8 pcm_obj, pcm_dsp_obj;
    u32 pcm_buf;
    u32 pcm_len;
    u64 pcm_check_at;
    u8 pcm_cut;
    NgTone tone;      /* the tones it is asked to play (tone.h) */
    NgCell cell;      /* the simulated GSM cell it receives (cell.h) */
    u32 cell_dropped; /* cell messages the full ring had no room for */
    NgMmc mmc;        /* MMC host controller 0x120600, see mmc.h */
    /* SIM interface and card, see asic.c */
    NgSimCard sim;
    int sim_absent; /* --no-sim test option: no card in the holder */
    int sim_on; /* card powered and out of reset */
    u16 sim_reg[NG_SIM_REGS];
    u16 sim_status;
    int sim_rx_want; /* receive count (+08 plus one), or 16-byte follow-on block */
    int sim_rx_got;  /* bytes received since that count was armed */
    u8 sim_rx[288];  /* received, not yet read */
    int sim_rx_pos, sim_rx_n;
    u8 sim_tx[32]; /* written, not yet sent */
    int sim_tx_n;
    u8 sim_out[NG_SIM_MAX_OUT * 2]; /* the card's answer, not yet sent */
    int sim_out_pos, sim_out_n;
    u64 sim_next_at; /* end of the character on the line; 0: idle */
} NgAsic;

void ng_asic_init(NgAsic *a, NgBus *bus, ArmCpu *cpu);
void ng_asic_reset(NgAsic *a);
/* Selects model-specific wiring (set before ng_machine_reset / run). */
void ng_asic_set_model(NgAsic *a, int is_rh29);
/* Test option: leave the SIM holder empty (the card never answers). */
void ng_asic_set_sim_absent(NgAsic *a, int absent);
/* Set the UEM RTC to a local time of day (seconds since midnight), with the
 * hardware day counter re-anchored at zero and the clock-set bit raised. */
void ng_asic_set_rtc_time(NgAsic *a, u64 seconds_of_day);
/* The keys held (NG_KEY_BIT mask), as the host reports them. */
void ng_asic_set_keys(NgAsic *a, u32 keys);

/* A device raises or lowers interrupt source `id` (0..95). */
void ng_asic_set_source(NgAsic *a, int id, int level);

/* Brings the timers up to CPU cycle `now` (raising their interrupts), and
 * says at which cycle the next timer interrupt falls (~0 for none). */
void ng_asic_advance(NgAsic *a, u64 now);
u64 ng_asic_next_event(const NgAsic *a);

/* [HYP] What the UEM's ADC result register reads (see asic.c). */
#define NG_UEM_ADC_RESULT  0x3A
#define NG_UEM_ADC_BATTERY 0x1E0 /* a Nokia battery's BSI, see asic.c */
#define NG_SBUS_ID_REG     0x80
#define NG_SBUS_ID         0x0442 /* [DEV] current-sensor chip id read on a phone */

#endif
