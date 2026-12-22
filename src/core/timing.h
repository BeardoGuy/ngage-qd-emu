/* N-GAGE-QD-emu: ARM920T instruction timing, in core (FCLK) cycles.
 *
 * Source: ARM9TDMI Technical Reference Manual (ARM DDI 0180), chapter
 * "Instruction Cycle Timings", assuming cache hits. Every value carries a
 * status:  [TRM]  taken from the manual,
 *          [CAL]  must be calibrated on a real N-Gage (see docs/ACCURACY.md).
 * Memory costs (cache misses, uncached accesses, table walks) are added
 * separately by the bus. */
#ifndef NG_TIMING_H
#define NG_TIMING_H

#define T_DP           1 /* [TRM] data processing */
#define T_DP_REGSHIFT  1 /* [TRM] extra cycle for register-specified shift */
#define T_PC_WRITE     2 /* [TRM] pipeline refill when an ALU op writes PC */
#define T_BRANCH       3 /* [TRM] B, BL, BX */
#define T_LDR          1 /* [TRM] LDR issue */
#define T_LDR_PC       5 /* [TRM] LDR into PC */
#define T_STR          1 /* [TRM] STR issue */
#define T_LOAD_LAT     1 /* [TRM] word load result latency (load-use stall) */
#define T_LOAD_LAT_SUB 2 /* [TRM] byte/halfword load result latency */
#define T_LDM_MIN      2 /* [CAL] LDM/STM with a single register */
#define T_LDM_PC       4 /* [CAL] extra for LDM loading PC */
#define T_SWP          2 /* [TRM] SWP/SWPB */
#define T_MRS          2 /* [CAL] */
#define T_MSR          1 /* [CAL] flags only */
#define T_MSR_CTRL     3 /* [CAL] MSR writing the control field */
#define T_MRC          3 /* [CAL] MRC p15 */
#define T_MCR          2 /* [CAL] MCR p15 */
#define T_EXCEPTION    3 /* [TRM] exception entry refill */
#define T_MUL_BASE     2 /* [CAL] MUL/MLA: base + early-termination steps */
#define T_MULL_BASE    3 /* [CAL] UMULL/SMULL/... */

#endif
