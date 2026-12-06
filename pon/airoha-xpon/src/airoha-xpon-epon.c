// SPDX-License-Identifier: GPL-2.0-only

#include <linux/airoha-eth.h>
#include <linux/bitfield.h>
#include <linux/delay.h>
#include <linux/iopoll.h>
#include <linux/jiffies.h>
#include <linux/netdevice.h>
#include <linux/pcs/pcs-airoha.h>
#include <linux/regmap.h>
#include <linux/seq_file.h>
#include <linux/sysfs.h>

#include "airoha-xpon-epon.h"
#include "airoha-xpon-oam.h"
#include "airoha-xpon-private.h"

/* XEPON PCS occupies the 0x1000 subwindow of the PON PHY resource. */
#define AIROHA_XEPON_PCS_BASE                  0x1000
#define AIROHA_XEPON_PCS_TX_CTRL               (AIROHA_XEPON_PCS_BASE + 0x018)
#define AIROHA_XEPON_PCS_RX_CTRL               (AIROHA_XEPON_PCS_BASE + 0x01c)
#define AIROHA_XEPON_PCS_INT_STATUS            (AIROHA_XEPON_PCS_BASE + 0x020)
#define AIROHA_XEPON_PCS_INT_ENABLE            (AIROHA_XEPON_PCS_BASE + 0x024)
#define AIROHA_XEPON_PCS_LOGIC_RESET           (AIROHA_XEPON_PCS_BASE + 0x034)
#define AIROHA_XEPON_PCS_RX_SYNC_STATUS        (AIROHA_XEPON_PCS_BASE + 0x06c)
#define AIROHA_XEPON_PCS_SFP_STATUS            (AIROHA_XEPON_PCS_BASE + 0x224)
#define AIROHA_XEPON_PCS_ALL_CODEWORDS         (AIROHA_XEPON_PCS_BASE + 0x294)
#define AIROHA_XEPON_PCS_NO_ERROR_CODEWORDS    (AIROHA_XEPON_PCS_BASE + 0x298)
#define AIROHA_XEPON_PCS_CORRECTED_CODEWORDS   (AIROHA_XEPON_PCS_BASE + 0x29c)
#define AIROHA_XEPON_PCS_UNCORRECTED_CODEWORDS (AIROHA_XEPON_PCS_BASE + 0x2a0)
#define AIROHA_XEPON_PCS_ERROR_BYTES           (AIROHA_XEPON_PCS_BASE + 0x2a4)
#define AIROHA_XEPON_PCS_ERROR_BITS            (AIROHA_XEPON_PCS_BASE + 0x2a8)
#define AIROHA_XEPON_PCS_FEC_ERROR_SECONDS     (AIROHA_XEPON_PCS_BASE + 0x2ac)
#define AIROHA_XEPON_PCS_SYNC_OK_COUNT         (AIROHA_XEPON_PCS_BASE + 0x2b8)
#define AIROHA_XEPON_PCS_SYNC_LOSS_COUNT       (AIROHA_XEPON_PCS_BASE + 0x2bc)

/* PHY_CSR_DUMMY_REG_RX maps to PON PHY offset 0x290. */
#define AIROHA_XEPON_PHY_CSR_DUMMY_RX  0x290
#define AIROHA_XEPON_PHY_CONTINUOUS_TX BIT(21)

#define AIROHA_XEPON_PCS_RX_ENABLE         0x80810302
#define AIROHA_XEPON_PCS_RX_DISABLE        0x80810300
#define AIROHA_XEPON_PCS_SYNC_OK           BIT(31)
#define AIROHA_XEPON_PCS_INT_SYNC_OK       BIT(31)
#define AIROHA_XEPON_PCS_INT_SYNC_LOSS     BIT(30)
#define AIROHA_XEPON_PCS_INT_LASER_LOSS    BIT(24)
#define AIROHA_XEPON_PCS_INT_NO_LASER_LOSS BIT(5)
#define AIROHA_XEPON_PCS_SFP_RX_LOS        BIT(28)
#define AIROHA_XEPON_PCS_INT_RX_MASK                                     \
	(AIROHA_XEPON_PCS_INT_SYNC_OK | AIROHA_XEPON_PCS_INT_SYNC_LOSS | \
	 AIROHA_XEPON_PCS_INT_LASER_LOSS | AIROHA_XEPON_PCS_INT_NO_LASER_LOSS)

/* XEPON_1G pairs the 10G MAC with the 1.25G GEPON PHY block. */
#define AIROHA_GEPON_PHYSET10              0x124
#define AIROHA_GEPON_PHYSTA1               0x130
#define AIROHA_GEPON_XPON_SETTING          0x138
#define AIROHA_GEPON_ERROR_BYTES           0x238
#define AIROHA_GEPON_ERROR_CODEWORDS       0x23c
#define AIROHA_GEPON_UNCORRECTED_CODEWORDS 0x240
#define AIROHA_GEPON_ALL_CODEWORDS         0x244
#define AIROHA_GEPON_FEC_ERROR_SECONDS     0x248
#define AIROHA_GEPON_SYNC_LOSS_COUNT       0x258
#define AIROHA_GEPON_XPON_STA              0x5e0
#define AIROHA_GEPON_INT_ENABLE            0x5f0
#define AIROHA_GEPON_INT_CLEAR             0x5f4
#define AIROHA_GEPON_INT_STATUS            0x5f8
#define AIROHA_GEPON_GPON_MODE             BIT(31)
#define AIROHA_GEPON_PHY_READY             GENMASK(20, 18)
#define AIROHA_GEPON_PHY_READY_VALUE       6
#define AIROHA_GEPON_STA_LOS               BIT(0)
#define AIROHA_GEPON_INT_LOS               BIT(0)
#define AIROHA_GEPON_INT_LOF               BIT(1)
#define AIROHA_GEPON_INT_PHY_READY         BIT(5)
#define AIROHA_GEPON_INT_NO_LOS            BIT(8)
#define AIROHA_GEPON_INT_RX_MASK                       \
	(AIROHA_GEPON_INT_LOS | AIROHA_GEPON_INT_LOF | \
	 AIROHA_GEPON_INT_PHY_READY | AIROHA_GEPON_INT_NO_LOS)

/* epon_base starts at XEPON_MAC_BASE + 0x6000. */
#define AIROHA_EPON_GLB_CFG                0x000
#define AIROHA_EPON_GLB_CFG2               0x004
#define AIROHA_EPON_INT_STATUS             0x010
#define AIROHA_EPON_INT_ENABLE             0x014
#define AIROHA_EPON_INT_STATUS2            0x018
#define AIROHA_EPON_INT_ENABLE2            0x01c
#define AIROHA_EPON_INT_STATUS3            0x020
#define AIROHA_EPON_INT_ENABLE3            0x024
#define AIROHA_EPON_LLID_DISCOVERY_CTRL    0x07c
#define AIROHA_EPON_LLID0_DISCOVERY_STATUS 0x080
#define AIROHA_EPON_MAC_ADDR_CFG           0x104
#define AIROHA_EPON_MAC_ADDR_VALUE         0x108
#define AIROHA_EPON_REPORT_CFG             0x124
#define AIROHA_EPON_REPORT_BITMAP          0x134
#define AIROHA_EPON_SYNC_TIME              0x1c4
#define AIROHA_EPON_MPCP_TIMEOUT_INTERVAL  0x1d8
#define AIROHA_EPON_TRX_ADJUST_TIME1       0x1e8
#define AIROHA_EPON_TRX_ADJUST_TIME2       0x1ec
#define AIROHA_EPON_TRX_ADJUST_TIME3       0x1f0
#define AIROHA_EPON_TRX_ADJUST_TIME4       0x1f4
#define AIROHA_EPON_TX_FETCH_CFG           0x200
#define AIROHA_EPON_TX_CAL_CONST           0x204
#define AIROHA_EPON_RX_OAM_COUNT           0x5ac
#define AIROHA_EPON_RX_MPCP_COUNT          0x5b0
#define AIROHA_EPON_TX_MPCP_COUNT          0x5e4

#define AIROHA_EPON_GLB_STOP_MASK       (BIT(8) | BIT(9) | BIT(12) | BIT(13))
#define AIROHA_EPON_GLB_DISCOVERY_BURST BIT(23)
#define AIROHA_EPON_GLB2_U10G_TX_MODE   BIT(16)

#define AIROHA_EPON_MAC_ADDR_WRITE BIT(31)
#define AIROHA_EPON_MAC_ADDR_BUSY  BIT(16)
#define AIROHA_EPON_MAC_ADDR_DWORD BIT(0)

#define AIROHA_EPON_INT_DISCOVERY_GATE    BIT(0)
#define AIROHA_EPON_INT_LLID0_REGISTER    BIT(1)
#define AIROHA_EPON_INT_MPCP_TIMEOUT      BIT(14)
#define AIROHA_EPON_INT_REGISTER_REQ_DONE BIT(24)
#define AIROHA_EPON_INT_REGISTER_ACK_DONE BIT(25)
#define AIROHA_EPON_INT_LINE_MASK                                           \
	(AIROHA_EPON_INT_DISCOVERY_GATE | AIROHA_EPON_INT_LLID0_REGISTER |  \
	 AIROHA_EPON_INT_MPCP_TIMEOUT | AIROHA_EPON_INT_REGISTER_REQ_DONE | \
	 AIROHA_EPON_INT_REGISTER_ACK_DONE)

#define AIROHA_EPON_DISCOVERY_LLID           GENMASK(4, 0)
/*
 * Discovery Gates to skip while the optical TX path reports not ready.
 *
 * The readiness flag is latched by the first successful burst, so on a cold
 * start it is necessarily clear and deferring would burn Gates without any
 * evidence that the path is dark. The stock firmware answers the very first
 * Gate and relies on the Gate cadence for retries, so do the same. Only a
 * line that has already registered once may skip a single Gate: at that point
 * the flag carries information, and one Gate covers the re-arm settle time.
 */
#define AIROHA_EPON_TX_DEFER_LIMIT 1
#define AIROHA_EPON_DISCOVERY_REQ_FLAG       BIT(8)
#define AIROHA_EPON_DISCOVERY_ACK_FLAG       BIT(12)
#define AIROHA_EPON_DISCOVERY_CMD_DONE       BIT(16)
#define AIROHA_EPON_DISCOVERY_COMMAND        GENMASK(31, 30)
#define AIROHA_EPON_COMMAND_REGISTER_REQUEST 1
#define AIROHA_EPON_COMMAND_NORMAL_REQUEST   2
#define AIROHA_EPON_COMMAND_REGISTER_ACK     3

#define AIROHA_EPON_LLID_VALUE          GENMASK(15, 0)
#define AIROHA_EPON_LLID_VALID          BIT(16)
#define AIROHA_EPON_REGISTER_FLAG       GENMASK(25, 24)
#define AIROHA_EPON_DISCOVERY_STATE     GENMASK(31, 30)
#define AIROHA_EPON_REGISTER_REREGISTER 0
#define AIROHA_EPON_REGISTER_DEREGISTER 1
#define AIROHA_EPON_REGISTER_ACK        2
#define AIROHA_EPON_REGISTER_NACK       3
#define AIROHA_EPON_STATE_UNREGISTERED  0
#define AIROHA_EPON_STATE_REGISTERING   1
#define AIROHA_EPON_STATE_REGISTERED    2

#define AIROHA_EPON_DISCOVERY_SYNC_UPDATE BIT(24)
#define AIROHA_EPON_DISCOVERY_RETRY_COUNT 3
#define AIROHA_EPON_NACK_SILENT_MS        60000
/*
 * Register Requests in a row that drew no MPCP message from the OLT at all.
 * A healthy cold start gets an ACK or a Deregister within two grants, so pure
 * silence means the bursts never reached the fibre and the MAC discovery state
 * machine latched. The unregistered MPCP timeout path escalates on this count
 * instead of retrying forever; measured on this hardware the first burst of a
 * cold module is occasionally dark even though the optics reports no fault.
 */
#define AIROHA_EPON_DISCOVERY_SILENT_REQUESTS 3
/*
 * A registered ONU that misses this many consecutive MPCP grants is not being
 * outvoted by the OLT: its burst engine stopped reaching the fibre. The EN7572
 * keeps a static bias in that state, so TX power collapses while every register
 * stays readable, and only a provider firmware reload clears it.
 */
#define AIROHA_EPON_TX_WEDGE_TIMEOUTS     3
#define AIROHA_EPON_TX_WEDGE_EPOCH_MS     5000
#define AIROHA_EPON_TX_WEDGE_RETRY_MS     30000
/*
 * Re-arming only repeats the frontend's prepare() cycle, so it can be tried
 * before the firmware reload that is the step which can come back dark.
 */
#define AIROHA_EPON_TX_REARM_ATTEMPTS     2
#define AIROHA_EPON_TX_REARM_RETRY_MS     15000
/* The standard MAC path starts at 0x20; OLT values are capped at 0x5f. */
#define AIROHA_EPON_SYNC_TIME_DEFAULT    0x20
#define AIROHA_EPON_SYNC_TIME_MAX        0x5f
#define AIROHA_EPON_TX_STAMP_ADJUST_BASE 0x002ffff1

#define AIROHA_SCU_RSTCTRL1         0x834
#define AIROHA_SCU_PON_MAC_RESET    BIT(31)
#define AIROHA_SCU_SSR3             0x94
#define AIROHA_SCU_EPON_LOGIC_RESET BIT(10)

static u32 airoha_epon_read(struct airoha_xpon *xpon, u32 reg)
{
	return readl(xpon->epon_base + reg);
}

static void airoha_epon_write(struct airoha_xpon *xpon, u32 reg, u32 value)
{
	writel(value, xpon->epon_base + reg);
}

static void airoha_epon_update_bits(struct airoha_xpon *xpon, u32 reg, u32 mask,
                                    u32 value)
{
	u32 old_value = airoha_epon_read(xpon, reg);

	airoha_epon_write(xpon, reg, (old_value & ~mask) | (value & mask));
}

bool airoha_xpon_mode_is_epon(enum airoha_xpon_mode mode)
{
	return mode == AIROHA_XPON_MODE_EPON_1G ||
	       mode == AIROHA_XPON_MODE_EPON_10G_1G ||
	       mode == AIROHA_XPON_MODE_EPON_10G_10G;
}

static enum airoha_pcs_pon_mode
airoha_xpon_epon_pcs_mode(struct airoha_xpon *xpon)
{
	if (xpon->active_mode == AIROHA_XPON_MODE_EPON_1G)
		return AIROHA_PCS_PON_MODE_EPON_1G;
	if (xpon->active_mode == AIROHA_XPON_MODE_EPON_10G_10G)
		return AIROHA_PCS_PON_MODE_EPON_10G_10G;
	return AIROHA_PCS_PON_MODE_EPON_10G_1G;
}

static bool airoha_xpon_epon_is_1g(struct airoha_xpon *xpon)
{
	return xpon->active_mode == AIROHA_XPON_MODE_EPON_1G;
}

bool airoha_xpon_epon_pcs_synced(struct airoha_xpon *xpon)
{
	if (airoha_xpon_epon_is_1g(xpon))
		return FIELD_GET(AIROHA_GEPON_PHY_READY,
		                 airoha_pon_phy_read(xpon,
		                                     AIROHA_GEPON_PHYSTA1)) ==
		       AIROHA_GEPON_PHY_READY_VALUE;

	return airoha_pon_phy_read(xpon, AIROHA_XEPON_PCS_RX_SYNC_STATUS) &
	       AIROHA_XEPON_PCS_SYNC_OK;
}

void airoha_xpon_epon_debug_pcs(struct airoha_xpon *xpon, struct seq_file *m)
{
	if (airoha_xpon_epon_is_1g(xpon)) {
		seq_printf(
			m,
			"phy_status_raw: 0x%08x\n"
			"xpon_status_raw: 0x%08x\n"
			"interrupt_status: 0x%08x\n"
			"interrupt_enable: 0x%08x\n"
			"error_bytes: %u\n"
			"error_codewords: %u\n"
			"uncorrected_codewords: %u\n"
			"all_codewords: %u\n"
			"fec_error_seconds: %u\n"
			"sync_loss_count_hw: %u\n",
			airoha_pon_phy_read(xpon, AIROHA_GEPON_PHYSTA1),
			airoha_pon_phy_read(xpon, AIROHA_GEPON_XPON_STA),
			airoha_pon_phy_read(xpon, AIROHA_GEPON_INT_STATUS),
			airoha_pon_phy_read(xpon, AIROHA_GEPON_INT_ENABLE),
			airoha_pon_phy_read(xpon, AIROHA_GEPON_ERROR_BYTES),
			airoha_pon_phy_read(xpon, AIROHA_GEPON_ERROR_CODEWORDS),
			airoha_pon_phy_read(xpon,
		                            AIROHA_GEPON_UNCORRECTED_CODEWORDS),
			airoha_pon_phy_read(xpon, AIROHA_GEPON_ALL_CODEWORDS),
			airoha_pon_phy_read(xpon,
		                            AIROHA_GEPON_FEC_ERROR_SECONDS),
			airoha_pon_phy_read(xpon,
		                            AIROHA_GEPON_SYNC_LOSS_COUNT));
		return;
	}

	seq_printf(
		m,
		"rx_control_raw: 0x%08x\n"
		"sync_status_raw: 0x%08x\n"
		"interrupt_status: 0x%08x\n"
		"interrupt_enable: 0x%08x\n"
		"sfp_status_raw: 0x%08x\n"
		"all_codewords: %u\n"
		"no_error_codewords: %u\n"
		"corrected_codewords: %u\n"
		"uncorrected_codewords: %u\n"
		"error_bytes: %u\n"
		"error_bits: %u\n"
		"fec_error_seconds: %u\n"
		"sync_ok_count_hw: %u\n"
		"sync_loss_count_hw: %u\n",
		airoha_pon_phy_read(xpon, AIROHA_XEPON_PCS_RX_CTRL),
		airoha_pon_phy_read(xpon, AIROHA_XEPON_PCS_RX_SYNC_STATUS),
		airoha_pon_phy_read(xpon, AIROHA_XEPON_PCS_INT_STATUS),
		airoha_pon_phy_read(xpon, AIROHA_XEPON_PCS_INT_ENABLE),
		airoha_pon_phy_read(xpon, AIROHA_XEPON_PCS_SFP_STATUS),
		airoha_pon_phy_read(xpon, AIROHA_XEPON_PCS_ALL_CODEWORDS),
		airoha_pon_phy_read(xpon, AIROHA_XEPON_PCS_NO_ERROR_CODEWORDS),
		airoha_pon_phy_read(xpon, AIROHA_XEPON_PCS_CORRECTED_CODEWORDS),
		airoha_pon_phy_read(xpon,
	                            AIROHA_XEPON_PCS_UNCORRECTED_CODEWORDS),
		airoha_pon_phy_read(xpon, AIROHA_XEPON_PCS_ERROR_BYTES),
		airoha_pon_phy_read(xpon, AIROHA_XEPON_PCS_ERROR_BITS),
		airoha_pon_phy_read(xpon, AIROHA_XEPON_PCS_FEC_ERROR_SECONDS),
		airoha_pon_phy_read(xpon, AIROHA_XEPON_PCS_SYNC_OK_COUNT),
		airoha_pon_phy_read(xpon, AIROHA_XEPON_PCS_SYNC_LOSS_COUNT));
}

void airoha_xpon_epon_debug_mac(struct airoha_xpon *xpon, struct seq_file *m)
{
	/* Active-line registers require EPON MAC initialization first. */
	seq_printf(m,
	           "interrupt_status: 0x%08x\n"
	           "interrupt_enable: 0x%08x\n"
	           "error_status: 0x%08x\n"
	           "error_enable: 0x%08x\n"
	           "global_config: 0x%08x\n"
	           "global_config2: 0x%08x\n"
	           "discovery_control: 0x%08x\n"
	           "llid0_status: 0x%08x\n"
	           "sync_time: 0x%04x\n"
	           "rx_mpcp: %u\n"
	           "tx_mpcp: %u\n"
	           "rx_oam: %u\n"
	           "mac_errors: %u\n"
	           "last_mac_error: 0x%08x\n"
	           "registered_timeout_streak: %u\n"
	           "unanswered_requests: %u\n"
	           "ever_registered: %u\n"
	           "burst_rearms: %u\n"
	           "frontend_reloads: %u\n",
	           airoha_epon_read(xpon, AIROHA_EPON_INT_STATUS),
	           airoha_epon_read(xpon, AIROHA_EPON_INT_ENABLE),
	           airoha_epon_read(xpon, AIROHA_EPON_INT_STATUS2),
	           airoha_epon_read(xpon, AIROHA_EPON_INT_ENABLE2),
	           airoha_epon_read(xpon, AIROHA_EPON_GLB_CFG),
	           airoha_epon_read(xpon, AIROHA_EPON_GLB_CFG2),
	           airoha_epon_read(xpon, AIROHA_EPON_LLID_DISCOVERY_CTRL),
	           airoha_epon_read(xpon, AIROHA_EPON_LLID0_DISCOVERY_STATUS),
	           airoha_epon_read(xpon, AIROHA_EPON_SYNC_TIME) & 0xffff,
	           airoha_epon_read(xpon, AIROHA_EPON_RX_MPCP_COUNT),
	           airoha_epon_read(xpon, AIROHA_EPON_TX_MPCP_COUNT),
	           airoha_epon_read(xpon, AIROHA_EPON_RX_OAM_COUNT),
	           xpon->epon.mac_error_count, xpon->epon.last_mac_error,
	           xpon->epon.registered_timeout_streak,
	           READ_ONCE(xpon->epon.requests_since_message),
	           xpon->epon.ever_registered,
	           xpon->epon.tx_rearm_count,
	           xpon->epon.frontend_reset_count);
}

static void airoha_xpon_epon_set_discovery_state(struct airoha_xpon *xpon,
                                                 u32 state)
{
	airoha_epon_update_bits(xpon, AIROHA_EPON_LLID0_DISCOVERY_STATUS,
	                        AIROHA_EPON_DISCOVERY_STATE,
	                        FIELD_PREP(AIROHA_EPON_DISCOVERY_STATE, state));
}

static int airoha_xpon_epon_wait_mac_table(struct airoha_xpon *xpon)
{
	u32 value;

	return readl_poll_timeout_atomic(
		xpon->epon_base + AIROHA_EPON_MAC_ADDR_CFG, value,
		!(value & AIROHA_EPON_MAC_ADDR_BUSY), 1, 100);
}

static int airoha_xpon_epon_program_mac(struct airoha_xpon *xpon)
{
	const u8 *mac = xpon->pon_netdev->dev_addr;
	u32 high = (u32)mac[0] << 8 | mac[1];
	u32 low = (u32)mac[2] << 24 | (u32)mac[3] << 16 | (u32)mac[4] << 8 |
	          mac[5];

	int ret;

	ret = airoha_xpon_epon_wait_mac_table(xpon);
	if (ret)
		return ret;

	/* Address-table dw_idx 0/1 select the low 32 and high 16 MAC bits. */
	airoha_epon_write(xpon, AIROHA_EPON_MAC_ADDR_VALUE, low);
	airoha_epon_write(xpon, AIROHA_EPON_MAC_ADDR_CFG,
	                  AIROHA_EPON_MAC_ADDR_WRITE);
	ret = airoha_xpon_epon_wait_mac_table(xpon);
	if (ret)
		return ret;

	airoha_epon_write(xpon, AIROHA_EPON_MAC_ADDR_VALUE, high);
	airoha_epon_write(xpon, AIROHA_EPON_MAC_ADDR_CFG,
	                  AIROHA_EPON_MAC_ADDR_WRITE |
	                          AIROHA_EPON_MAC_ADDR_DWORD);

	return airoha_xpon_epon_wait_mac_table(xpon);
}

static void airoha_xpon_epon_reset_registration(struct airoha_xpon *xpon)
{
	if (xpon->epon.registered_since) {
		xpon->epon.last_registration_lifetime =
			jiffies - xpon->epon.registered_since;
		xpon->epon.registered_since = 0;
	}
	airoha_xpon_oam_set_link(xpon->oam, false, 0, 0);
	airoha_xpon_set_data_path_link(xpon, false);
	airoha_eth_pon_configure_epon(xpon->pon_netdev, 0, false);
	xpon->service_ready = false;
	xpon->data_path.count = 0;
	xpon->data_path.configured = false;
	xpon->epon.llid = 0;
	xpon->epon.llid_valid = false;
	xpon->epon.discovery_retry = 0;
	xpon->epon.tx_deferrals = 0;
	xpon->epon.denied_until = 0;
	xpon->epon.mpcp_state = AIROHA_EPON_MPCP_REGISTERING;
	xpon->lifecycle = AIROHA_XPON_PROTOCOL_ACTIVATING;
	airoha_xpon_epon_set_discovery_state(xpon,
	                                     AIROHA_EPON_STATE_UNREGISTERED);
	airoha_xpon_epon_set_discovery_state(xpon,
	                                     AIROHA_EPON_STATE_REGISTERING);
	airoha_xpon_leds_update(xpon);
}

static void airoha_xpon_epon_enter_denied(struct airoha_xpon *xpon)
{
	airoha_xpon_epon_reset_registration(xpon);
	/* An explicit OLT NACK proves upstream bursts reached the OLT. */
	xpon->epon.frontend_reset_pending = false;
	xpon->epon.frontend_reset_deferred = false;
	xpon->epon.mpcp_state = AIROHA_EPON_MPCP_DENIED;
	xpon->epon.denied_until =
		jiffies + msecs_to_jiffies(AIROHA_EPON_NACK_SILENT_MS);
}

static void airoha_xpon_epon_send_deregister(struct airoha_xpon *xpon)
{
	u32 command;

	if (xpon->epon.mpcp_state != AIROHA_EPON_MPCP_REGISTERED)
		return;

	command = FIELD_PREP(AIROHA_EPON_DISCOVERY_LLID, xpon->epon.channel) |
	          AIROHA_EPON_DISCOVERY_REQ_FLAG |
	          FIELD_PREP(AIROHA_EPON_DISCOVERY_COMMAND,
	                     AIROHA_EPON_COMMAND_NORMAL_REQUEST);
	airoha_epon_write(xpon, AIROHA_EPON_LLID_DISCOVERY_CTRL, command);
}

/* A transient recovery error can leave the frontend unprepared for MAC restart. */
static int airoha_xpon_epon_arm_tx(struct airoha_xpon *xpon)
{
	const struct airoha_xpon_mode_info *mode;
	int ret;

	ret = airoha_pon_frontend_set_tx_enable(xpon->frontend, true);
	if (ret != -EAGAIN)
		return ret;

	mode = airoha_xpon_mode_info(xpon->active_mode);
	if (!mode)
		return -EOPNOTSUPP;

	dev_warn(xpon->dev,
	         "preparing optical frontend before EPON TX restart\n");
	ret = airoha_pon_frontend_prepare(xpon->frontend, mode->frontend_mode);
	if (ret) {
		dev_err(xpon->dev,
		        "re-preparing the optical frontend failed: %d\n", ret);
		return ret;
	}

	return airoha_pon_frontend_set_tx_enable(xpon->frontend, true);
}

static int airoha_xpon_epon_start_mac(struct airoha_xpon *xpon)
{
	u32 tx_cal;
	int ret;

	/* epon_mac_reset() pulses RSTCTRL1[31] before holding SSR3[10]. */
	regmap_set_bits(xpon->scu, AIROHA_SCU_RSTCTRL1,
	                AIROHA_SCU_PON_MAC_RESET);
	udelay(1);
	regmap_clear_bits(xpon->scu, AIROHA_SCU_RSTCTRL1,
	                  AIROHA_SCU_PON_MAC_RESET);
	regmap_set_bits(xpon->scu, AIROHA_SCU_SSR3,
	                AIROHA_SCU_EPON_LOGIC_RESET);
	udelay(1);

	airoha_epon_write(xpon, AIROHA_EPON_TRX_ADJUST_TIME1, 0x0000fff6);
	airoha_epon_write(xpon, AIROHA_EPON_TRX_ADJUST_TIME2, 0x00000006);
	airoha_epon_write(xpon, AIROHA_EPON_TX_FETCH_CFG, 0x002a03e8);
	xpon->epon.sync_time = AIROHA_EPON_SYNC_TIME_DEFAULT;

	/* PHY readiness gates EPON MAC logic reset release. */
	regmap_clear_bits(xpon->scu, AIROHA_SCU_SSR3,
	                  AIROHA_SCU_EPON_LOGIC_RESET);
	udelay(1);

	airoha_epon_write(xpon, AIROHA_EPON_INT_ENABLE, 0);
	airoha_epon_write(xpon, AIROHA_EPON_INT_ENABLE2, 0);
	airoha_epon_write(xpon, AIROHA_EPON_INT_ENABLE3, 0);
	airoha_epon_write(xpon, AIROHA_EPON_INT_STATUS, U32_MAX);
	airoha_epon_write(xpon, AIROHA_EPON_INT_STATUS2, 0x1fff);
	airoha_epon_write(xpon, AIROHA_EPON_INT_STATUS3, U32_MAX);
	atomic_set(&xpon->epon.pending_events, 0);
	atomic_set(&xpon->epon.pending_error_events, 0);
	xpon->epon.discovery_seen = false;

	airoha_epon_update_bits(xpon, AIROHA_EPON_GLB_CFG,
	                        AIROHA_EPON_GLB_DISCOVERY_BURST |
	                                AIROHA_EPON_GLB_STOP_MASK,
	                        AIROHA_EPON_GLB_DISCOVERY_BURST);
	airoha_epon_update_bits(
		xpon, AIROHA_EPON_GLB_CFG2, AIROHA_EPON_GLB2_U10G_TX_MODE,
		xpon->active_mode == AIROHA_XPON_MODE_EPON_10G_10G ?
			AIROHA_EPON_GLB2_U10G_TX_MODE :
			0);
	/*
	 * Clearing PHY_CSR_DUMMY_REG_RX[21] selects grant-controlled burst mode.
	 * The frontend holds BEN and board TX_DISABLE until line activation, so
	 * the PHY mode can be selected before the first Discovery Gate.
	 */
	airoha_pon_phy_update_bits(xpon, AIROHA_XEPON_PHY_CSR_DUMMY_RX,
	                           AIROHA_XEPON_PHY_CONTINUOUS_TX, 0);

	/* 10G EPON reports across 16 queue bits with report configuration 1. */
	airoha_epon_write(xpon, AIROHA_EPON_REPORT_BITMAP, 0xffff);
	airoha_epon_write(xpon, AIROHA_EPON_REPORT_CFG, 1);
	/*
	 * Bit 24 lets the first Discovery Gate capture the OLT sync_time. Clear
	 * it after REGISTER_REQ_DONE to retain the learned value.
	 */
	airoha_epon_write(xpon, AIROHA_EPON_MPCP_TIMEOUT_INTERVAL,
	                  AIROHA_EPON_DISCOVERY_SYNC_UPDATE | 0x1f4);
	tx_cal = airoha_epon_read(xpon, AIROHA_EPON_TX_CAL_CONST);
	airoha_epon_write(xpon, AIROHA_EPON_TX_CAL_CONST,
	                  (tx_cal & ~GENMASK(5, 0)) | 8);
	if (airoha_xpon_epon_is_1g(xpon)) {
		airoha_epon_update_bits(xpon, AIROHA_EPON_TRX_ADJUST_TIME2,
		                        GENMASK(15, 0), 0x18);
	} else {
		airoha_epon_update_bits(xpon, AIROHA_EPON_TRX_ADJUST_TIME4,
		                        GENMASK(31, 16), 0xff90 << 16);
	}
	if (xpon->active_mode == AIROHA_XPON_MODE_EPON_10G_10G)
		airoha_epon_update_bits(xpon, AIROHA_EPON_TRX_ADJUST_TIME3,
		                        GENMASK(15, 0), 0x8);

	ret = airoha_xpon_epon_program_mac(xpon);
	if (ret)
		return ret;
	xpon->epon.channel = 0;
	airoha_xpon_epon_reset_registration(xpon);
	/* MPCP grants control BEN while the MAC is in burst mode. */
	ret = airoha_xpon_epon_arm_tx(xpon);
	if (ret)
		return ret;
	xpon->tx_armed = true;

	airoha_epon_write(xpon, AIROHA_EPON_INT_ENABLE2, 0x1fff);
	airoha_epon_write(xpon, AIROHA_EPON_INT_ENABLE,
	                  AIROHA_EPON_INT_LINE_MASK);
	xpon->mac_initialized = true;

	dev_info(xpon->dev,
	         "%s MAC started; LLID0 is waiting for a Discovery Gate\n",
	         airoha_xpon_mode_name(xpon->active_mode));
	return 0;
}

static int airoha_xpon_epon_start_1g_rx(struct airoha_xpon *xpon, bool retrain)
{
	int ret;

	airoha_pon_phy_write(xpon, AIROHA_GEPON_INT_ENABLE, 0);
	airoha_pon_phy_update_bits(xpon, AIROHA_GEPON_PHYSET10,
	                           AIROHA_GEPON_GPON_MODE, 0);
	airoha_pon_phy_write(xpon, AIROHA_GEPON_XPON_SETTING,
	                     xpon->frontend_link.gepon_xpon_setting);

	if (retrain) {
		ret = airoha_pcs_pon_retrain_rx(xpon->pcs);
	} else {
		ret = airoha_pcs_pon_config_rx(
			xpon->pcs, AIROHA_PCS_PON_MODE_EPON_1G,
			xpon->frontend_link.pma_xpon_setting0,
			xpon->frontend_link.pma_xpon_setting1);
		if (!ret) {
			xpon->pcs_profile = AIROHA_PCS_PON_MODE_EPON_1G;
			xpon->pcs_profile_valid = true;
		}
	}
	if (ret)
		return ret;

	airoha_pon_phy_write(xpon, AIROHA_GEPON_INT_CLEAR, U32_MAX);
	airoha_pon_phy_write(xpon, AIROHA_GEPON_INT_ENABLE,
	                     AIROHA_GEPON_INT_RX_MASK);

	xpon->epon.pcs_synced = false;
	xpon->epon.sync_loss_since = 0;
	xpon->rx_active = true;
	xpon->stats.rx_start_count++;
	xpon->lifecycle = AIROHA_XPON_WAIT_LINE_SYNC;
	return 0;
}

int airoha_xpon_epon_start_rx(struct airoha_xpon *xpon)
{
	enum airoha_pcs_pon_mode pcs_mode = airoha_xpon_epon_pcs_mode(xpon);
	bool retrain = xpon->pcs_profile_valid && xpon->pcs_profile == pcs_mode;
	int ret;

	if (airoha_xpon_epon_is_1g(xpon))
		return airoha_xpon_epon_start_1g_rx(xpon, retrain);

	airoha_pon_phy_write(xpon, AIROHA_XEPON_PCS_INT_ENABLE, 0);
	airoha_pon_phy_write(xpon, AIROHA_XEPON_PCS_RX_CTRL,
	                     AIROHA_XEPON_PCS_RX_DISABLE);
	airoha_pon_phy_write(xpon, AIROHA_XEPON_PCS_LOGIC_RESET, 0);
	usleep_range(1000, 1200);

	if (retrain) {
		ret = airoha_pcs_pon_retrain_rx(xpon->pcs);
	} else {
		ret = airoha_pcs_pon_config_rx(
			xpon->pcs, pcs_mode,
			xpon->frontend_link.pma_xpon_setting0,
			xpon->frontend_link.pma_xpon_setting1);
		if (!ret) {
			xpon->pcs_profile = pcs_mode;
			xpon->pcs_profile_valid = true;
		}
	}
	if (ret)
		return ret;

	/*
	 * config_rx()/retrain_rx() reset XFI, PCS, and SFP_STATUS polarity.
	 * Restore the frontend's board-specific BEN polarity before releasing PCS;
	 * MPCP grants and the frontend TX gate then jointly constrain bursts.
	 */
	airoha_pon_phy_write(xpon, AIROHA_XEPON_PCS_SFP_STATUS,
	                     xpon->frontend_link.xepon_sfp_status);
	airoha_pon_phy_write(xpon, AIROHA_XEPON_PCS_LOGIC_RESET, 1);
	usleep_range(1000, 1200);
	airoha_pon_phy_write(xpon, AIROHA_XEPON_PCS_INT_STATUS, U32_MAX);
	airoha_pon_phy_write(xpon, AIROHA_XEPON_PCS_INT_ENABLE,
	                     AIROHA_XEPON_PCS_INT_RX_MASK);
	airoha_pon_phy_write(xpon, AIROHA_XEPON_PCS_RX_CTRL,
	                     AIROHA_XEPON_PCS_RX_ENABLE);

	xpon->epon.pcs_synced = false;
	xpon->epon.sync_loss_since = 0;
	xpon->rx_active = true;
	xpon->stats.rx_start_count++;
	xpon->lifecycle = AIROHA_XPON_WAIT_LINE_SYNC;
	return 0;
}

void airoha_xpon_epon_stop_rx(struct airoha_xpon *xpon)
{
	airoha_pon_frontend_set_tx_enable(xpon->frontend, false);
	xpon->tx_armed = false;
	airoha_epon_write(xpon, AIROHA_EPON_INT_ENABLE, 0);
	airoha_epon_write(xpon, AIROHA_EPON_INT_ENABLE2, 0);
	airoha_epon_write(xpon, AIROHA_EPON_INT_ENABLE3, 0);
	if (airoha_xpon_epon_is_1g(xpon)) {
		airoha_pon_phy_write(xpon, AIROHA_GEPON_INT_ENABLE, 0);
	} else {
		airoha_pon_phy_write(xpon, AIROHA_XEPON_PCS_INT_ENABLE, 0);
		airoha_pon_phy_write(xpon, AIROHA_XEPON_PCS_RX_CTRL,
		                     AIROHA_XEPON_PCS_RX_DISABLE);
	}
	regmap_set_bits(xpon->scu, AIROHA_SCU_SSR3,
	                AIROHA_SCU_EPON_LOGIC_RESET);
	airoha_pcs_pon_stop_rx(xpon->pcs);
	airoha_xpon_epon_reset_registration(xpon);
	xpon->epon.frontend_reset_pending = false;
	xpon->epon.frontend_reset_deferred = false;
	xpon->epon.pcs_synced = false;
	xpon->epon.sync_loss_since = 0;
	xpon->mac_initialized = false;
	xpon->rx_active = false;
}

void airoha_xpon_epon_mask_irqs(struct airoha_xpon *xpon)
{
	airoha_epon_write(xpon, AIROHA_EPON_INT_ENABLE, 0);
	airoha_epon_write(xpon, AIROHA_EPON_INT_ENABLE2, 0);
	airoha_epon_write(xpon, AIROHA_EPON_INT_ENABLE3, 0);
	if (airoha_xpon_epon_is_1g(xpon))
		airoha_pon_phy_write(xpon, AIROHA_GEPON_INT_ENABLE, 0);
	else
		airoha_pon_phy_write(xpon, AIROHA_XEPON_PCS_INT_ENABLE, 0);
	atomic_set(&xpon->epon.pending_events, 0);
	atomic_set(&xpon->epon.pending_error_events, 0);
}

bool airoha_xpon_epon_los(struct airoha_xpon *xpon)
{
	if (airoha_xpon_epon_is_1g(xpon))
		return airoha_pon_phy_read(xpon, AIROHA_GEPON_XPON_STA) &
		       AIROHA_GEPON_STA_LOS;

	return !!(airoha_pon_phy_read(xpon, AIROHA_XEPON_PCS_SFP_STATUS) &
	          AIROHA_XEPON_PCS_SFP_RX_LOS);
}

static void airoha_xpon_epon_apply_sync_time(struct airoha_xpon *xpon)
{
	u16 observed, effective;

	/*
	 * A Discovery Gate updates the MAC sync_time. A zero OLT value keeps the
	 * current epoch's value; a valid OLT value seeds later Gates.
	 */
	observed = airoha_epon_read(xpon, AIROHA_EPON_SYNC_TIME) & 0xffff;
	if (observed == 0)
		effective = xpon->epon.sync_time;
	else
		effective = min_t(u16, observed, AIROHA_EPON_SYNC_TIME_MAX);

	if (effective != observed)
		airoha_epon_write(xpon, AIROHA_EPON_SYNC_TIME, effective);
	xpon->epon.sync_time = effective;
	airoha_epon_write(xpon, AIROHA_EPON_TRX_ADJUST_TIME1,
	                  AIROHA_EPON_TX_STAMP_ADJUST_BASE +
	                          ((u32)effective << 16));
}

static void
airoha_xpon_epon_send_register_request_fast(struct airoha_xpon *xpon)
{
	u32 command;

	/* Three responses followed by one skipped Gate stagger upstream attempts. */
	if (xpon->epon.discovery_retry) {
		xpon->epon.discovery_retry--;
		if (!xpon->epon.discovery_retry)
			return;
	} else {
		xpon->epon.discovery_retry = AIROHA_EPON_DISCOVERY_RETRY_COUNT;
	}

	airoha_xpon_epon_apply_sync_time(xpon);

	airoha_xpon_epon_set_discovery_state(xpon,
	                                     AIROHA_EPON_STATE_REGISTERING);
	command = FIELD_PREP(AIROHA_EPON_DISCOVERY_LLID, 0) |
	          FIELD_PREP(AIROHA_EPON_DISCOVERY_COMMAND,
	                     AIROHA_EPON_COMMAND_REGISTER_REQUEST);
	/*
	 * REGISTER_REQUEST uses command 1 and a separate bit-8 request flag.
	 * A clear request flag yields LLID_DISCOVERY_CTRL value 0x40000000.
	 */
	/* writel() orders timestamp and state updates before the MPCP command. */
	airoha_epon_write(xpon, AIROHA_EPON_LLID_DISCOVERY_CTRL, command);
	WRITE_ONCE(xpon->epon.requests_since_message,
	           READ_ONCE(xpon->epon.requests_since_message) + 1);
	atomic_inc(&xpon->epon.register_request_count);
}

static void airoha_xpon_epon_handle_register(struct airoha_xpon *xpon)
{
	u32 status = airoha_epon_read(xpon, AIROHA_EPON_LLID0_DISCOVERY_STATUS);
	u32 flag = FIELD_GET(AIROHA_EPON_REGISTER_FLAG, status);
	u32 command;

	xpon->epon.last_register_status = status;
	xpon->epon.register_message_count++;
	/* Any MPCP message proves the burst reached the OLT. */
	WRITE_ONCE(xpon->epon.requests_since_message, 0);
	if (flag == AIROHA_EPON_REGISTER_DEREGISTER) {
		xpon->epon.deregister_count++;
		dev_info(xpon->dev, "EPON deregister received: status=0x%08x\n",
		         status);
		airoha_xpon_epon_reset_registration(xpon);
		return;
	}
	if (flag == AIROHA_EPON_REGISTER_NACK) {
		xpon->epon.nack_count++;
		dev_warn_ratelimited(
			xpon->dev,
			"EPON registration denied: status=0x%08x, retry delayed %u ms\n",
			status, AIROHA_EPON_NACK_SILENT_MS);
		airoha_xpon_epon_enter_denied(xpon);
		return;
	}
	if (flag != AIROHA_EPON_REGISTER_ACK &&
	    flag != AIROHA_EPON_REGISTER_REREGISTER)
		return;
	if (!(status & AIROHA_EPON_LLID_VALID))
		return;
	if (flag == AIROHA_EPON_REGISTER_REREGISTER)
		xpon->epon.reregister_count++;

	xpon->epon.llid = FIELD_GET(AIROHA_EPON_LLID_VALUE, status);
	xpon->epon.llid_valid = true;
	xpon->epon.mpcp_state = AIROHA_EPON_MPCP_REGISTER_PENDING;
	command = FIELD_PREP(AIROHA_EPON_DISCOVERY_LLID, 0) |
	          AIROHA_EPON_DISCOVERY_ACK_FLAG |
	          AIROHA_EPON_DISCOVERY_CMD_DONE |
	          FIELD_PREP(AIROHA_EPON_DISCOVERY_COMMAND,
	                     AIROHA_EPON_COMMAND_REGISTER_ACK);
	airoha_epon_write(xpon, AIROHA_EPON_LLID_DISCOVERY_CTRL, command);
}

static void airoha_xpon_epon_complete_registration(struct airoha_xpon *xpon)
{
	int ret;

	if (xpon->epon.mpcp_state != AIROHA_EPON_MPCP_REGISTER_PENDING ||
	    !xpon->epon.llid_valid)
		return;

	airoha_xpon_epon_set_discovery_state(xpon,
	                                     AIROHA_EPON_STATE_REGISTERED);
	ret = airoha_eth_pon_configure_epon(xpon->pon_netdev,
	                                    xpon->epon.channel, true);
	if (ret) {
		xpon->last_start_error = ret;
		airoha_xpon_epon_reset_registration(xpon);
		return;
	}

	xpon->epon.mpcp_state = AIROHA_EPON_MPCP_REGISTERED;
	xpon->epon.register_ack_count++;
	xpon->epon.ever_registered = true;
	xpon->epon.requests_since_message = 0;
	xpon->epon.registered_since = jiffies;
	xpon->epon.registration_epoch++;
	xpon->data_path.configured = true;
	xpon->lifecycle = AIROHA_XPON_OPERATIONAL;
	airoha_xpon_oam_set_link(xpon->oam, true, xpon->epon.llid,
	                         xpon->epon.channel);
	airoha_xpon_set_data_path_link(xpon, true);
	airoha_xpon_leds_update(xpon);
	dev_info(xpon->dev, "EPON LLID0 registered: LLID=0x%04x\n",
	         xpon->epon.llid);
}

irqreturn_t airoha_xpon_epon_irq_fast(struct airoha_xpon *xpon)
{
	u32 enabled = airoha_epon_read(xpon, AIROHA_EPON_INT_ENABLE);
	u32 events = airoha_epon_read(xpon, AIROHA_EPON_INT_STATUS) & enabled;
	u32 error_enabled = airoha_epon_read(xpon, AIROHA_EPON_INT_ENABLE2);
	u32 error_events = airoha_epon_read(xpon, AIROHA_EPON_INT_STATUS2) &
	                   error_enabled;

	if (!events && !error_events)
		return IRQ_NONE;
	if (events)
		airoha_epon_write(xpon, AIROHA_EPON_INT_STATUS, events);
	if (error_events)
		airoha_epon_write(xpon, AIROHA_EPON_INT_STATUS2, error_events);
	if (READ_ONCE(xpon->stopping))
		return IRQ_HANDLED;

	/*
	 * The hard IRQ clears W1C status and publishes pending bits. Discovery
	 * Gates use the bounded fast path; sleepable transitions stay in the thread.
	 */
	if (error_events)
		atomic_or(error_events, &xpon->epon.pending_error_events);
	if (events & ~AIROHA_EPON_INT_DISCOVERY_GATE)
		atomic_or(events & ~AIROHA_EPON_INT_DISCOVERY_GATE,
		          &xpon->epon.pending_events);

	if (events & AIROHA_EPON_INT_DISCOVERY_GATE) {
		atomic_inc(&xpon->epon.discovery_gate_count);
		/* The thread emits the first Gate while hard IRQ latency stays bounded. */
		if (!READ_ONCE(xpon->epon.discovery_seen)) {
			WRITE_ONCE(xpon->epon.discovery_seen, true);
			atomic_or(AIROHA_EPON_INT_DISCOVERY_GATE,
			          &xpon->epon.pending_events);
		}
		if (READ_ONCE(xpon->tx_armed) &&
		    !(events & AIROHA_EPON_INT_REGISTER_REQ_DONE) &&
		    READ_ONCE(xpon->epon.mpcp_state) !=
		            AIROHA_EPON_MPCP_REGISTERED &&
		    READ_ONCE(xpon->epon.mpcp_state) !=
		            AIROHA_EPON_MPCP_DENIED) {
			/*
			 * Only a line that has already carried a Register Request to
			 * the OLT may defer. The ready flag is latched by the first
			 * successful burst, so on a cold start it is always clear and
			 * deferring would discard Gates on no evidence at all: the
			 * first Gate is answered immediately, exactly like the stock
			 * firmware, and a dark burst is left to the re-arm ladder.
			 */
			if (READ_ONCE(xpon->epon.ever_registered) &&
			    !airoha_pon_frontend_tx_ready(xpon->frontend) &&
			    READ_ONCE(xpon->epon.tx_deferrals) <
			            AIROHA_EPON_TX_DEFER_LIMIT) {
				unsigned int deferrals =
					READ_ONCE(xpon->epon.tx_deferrals) + 1;

				WRITE_ONCE(xpon->epon.tx_deferrals, deferrals);
				if (deferrals == 1)
					dev_info(xpon->dev,
					         "TX path not ready, deferring the Register Request to the next Discovery Gate (up to %u)\n",
					         AIROHA_EPON_TX_DEFER_LIMIT);
			} else {
				WRITE_ONCE(xpon->epon.tx_deferrals, 0);
				airoha_xpon_epon_send_register_request_fast(xpon);
			}
		}
	}

	if (atomic_read(&xpon->epon.pending_events) ||
	    atomic_read(&xpon->epon.pending_error_events))
		return IRQ_WAKE_THREAD;

	return IRQ_HANDLED;
}

irqreturn_t airoha_xpon_epon_irq(struct airoha_xpon *xpon)
{
	u32 events = atomic_xchg(&xpon->epon.pending_events, 0);
	u32 error_events = atomic_xchg(&xpon->epon.pending_error_events, 0);

	if (!events && !error_events)
		return IRQ_NONE;
	if (READ_ONCE(xpon->stopping))
		return IRQ_HANDLED;
	mutex_lock(&xpon->state_lock);
	if (xpon->stopping || !xpon->active_mode_valid ||
	    !airoha_xpon_mode_is_epon(xpon->active_mode))
		goto out_unlock;
	if (error_events) {
		xpon->epon.last_mac_error = error_events;
		xpon->epon.mac_error_count += hweight32(error_events);
		dev_warn_ratelimited(xpon->dev,
		                     "EPON MAC error interrupt: 0x%04x\n",
		                     error_events);
	}
	if (events & AIROHA_EPON_INT_DISCOVERY_GATE)
		dev_info(
			xpon->dev,
			"EPON first Discovery Gate received: sync_time=0x%04x, tx_armed=%u\n",
			xpon->epon.sync_time, xpon->tx_armed);

	/* Consume Register Request completion before a coalesced Discovery Gate. */
	if (events & AIROHA_EPON_INT_REGISTER_REQ_DONE)
		airoha_epon_update_bits(xpon, AIROHA_EPON_MPCP_TIMEOUT_INTERVAL,
		                        AIROHA_EPON_DISCOVERY_SYNC_UPDATE, 0);
	if (events & AIROHA_EPON_INT_REGISTER_REQ_DONE) {
		xpon->epon.mpcp_state = AIROHA_EPON_MPCP_REGISTER_REQUEST;
		dev_info_ratelimited(
			xpon->dev,
			"EPON Register Request completed: requests=%d\n",
			atomic_read(&xpon->epon.register_request_count));
	}
	if (events & AIROHA_EPON_INT_LLID0_REGISTER)
		airoha_xpon_epon_handle_register(xpon);
	if (events & AIROHA_EPON_INT_REGISTER_ACK_DONE)
		airoha_xpon_epon_complete_registration(xpon);
	if (events & AIROHA_EPON_INT_MPCP_TIMEOUT) {
		xpon->epon.mpcp_timeout_count++;
		/*
		 * Timeouts outside the registered state belong to normal discovery
		 * and must not escalate; a registered MAC has a grant every period.
		 */
		if (xpon->epon.mpcp_state == AIROHA_EPON_MPCP_REGISTERED) {
			unsigned long stable_at =
				xpon->epon.registered_since +
				msecs_to_jiffies(AIROHA_EPON_TX_WEDGE_EPOCH_MS);

			/*
			 * Only a tight re-registration loop escalates: a registration
			 * that survives for a while proves the burst path works.
			 */
			if (!time_before(jiffies, stable_at)) {
				xpon->epon.registered_timeout_streak = 0;
				xpon->epon.tx_rearm_count = 0;
				xpon->epon.frontend_reset_pending = false;
				xpon->epon.frontend_reset_deferred = false;
			}
			xpon->epon.registered_timeout_streak++;
			if (xpon->epon.registered_timeout_streak >=
			            AIROHA_EPON_TX_WEDGE_TIMEOUTS ||
			    xpon->epon.frontend_reset_pending) {
				xpon->epon.frontend_reset_pending = true;
				mod_delayed_work(system_wq, &xpon->link_work, 0);
			}
		} else {
			xpon->epon.registered_timeout_streak = 0;
			/*
			 * Still in discovery. A cold module can emit nothing on the
			 * first grants, and the MAC then latches its discovery state
			 * machine: every later Gate is ignored and the 1 s timeout
			 * merely repeats. Silence across several answered Gates is the
			 * only evidence the driver has, so escalate the same re-arm
			 * ladder a registered wedge uses. Before this, only a line that
			 * had already registered could ever recover.
			 */
			if (xpon->epon.mpcp_state != AIROHA_EPON_MPCP_DENIED &&
			    READ_ONCE(xpon->epon.requests_since_message) >=
			            AIROHA_EPON_DISCOVERY_SILENT_REQUESTS) {
				unsigned int silent =
					READ_ONCE(xpon->epon.requests_since_message);

				WRITE_ONCE(xpon->epon.requests_since_message, 0);
				dev_warn(xpon->dev,
				         "EPON discovery wedged: %u unanswered Register Requests, no MPCP message from the OLT; re-arming the burst path\n",
				         silent);
				xpon->epon.frontend_reset_pending = true;
				mod_delayed_work(system_wq, &xpon->link_work, 0);
			}
		}
		dev_warn_ratelimited(
			xpon->dev,
			"EPON MPCP timeout: state=%u llid_valid=%u\n",
			xpon->epon.mpcp_state, xpon->epon.llid_valid);
		airoha_xpon_epon_send_deregister(xpon);
		airoha_xpon_epon_reset_registration(xpon);
	}
out_unlock:
	mutex_unlock(&xpon->state_lock);
	return IRQ_HANDLED;
}

irqreturn_t airoha_xpon_epon_phy_irq(struct airoha_xpon *xpon)
{
	u32 raw_events;
	u32 enabled =
		airoha_pon_phy_read(xpon, airoha_xpon_epon_is_1g(xpon) ?
	                                          AIROHA_GEPON_INT_ENABLE :
	                                          AIROHA_XEPON_PCS_INT_ENABLE);
	u32 events;

	if (airoha_xpon_epon_is_1g(xpon)) {
		raw_events =
			airoha_pon_phy_read(xpon, AIROHA_GEPON_INT_STATUS) &
			enabled;
		if (!raw_events)
			return IRQ_NONE;
		airoha_pon_phy_write(xpon, AIROHA_GEPON_INT_CLEAR, raw_events);
		events = 0;
		if (raw_events & AIROHA_GEPON_INT_PHY_READY)
			events |= AIROHA_XEPON_PCS_INT_SYNC_OK;
		if (raw_events & AIROHA_GEPON_INT_LOF)
			events |= AIROHA_XEPON_PCS_INT_SYNC_LOSS;
		if (raw_events & AIROHA_GEPON_INT_LOS)
			events |= AIROHA_XEPON_PCS_INT_LASER_LOSS;
		if (raw_events & AIROHA_GEPON_INT_NO_LOS)
			events |= AIROHA_XEPON_PCS_INT_NO_LASER_LOSS;
	} else {
		events =
			airoha_pon_phy_read(xpon, AIROHA_XEPON_PCS_INT_STATUS) &
			enabled;
		if (!events)
			return IRQ_NONE;
		airoha_pon_phy_write(xpon, AIROHA_XEPON_PCS_INT_STATUS, events);
	}

	if (READ_ONCE(xpon->stopping))
		return IRQ_HANDLED;

	/* PCS may latch SYNC_OK and SYNC_LOSS together; use current sync state. */
	if (!airoha_xpon_epon_is_1g(xpon) &&
	    (events &
	     (AIROHA_XEPON_PCS_INT_SYNC_OK | AIROHA_XEPON_PCS_INT_SYNC_LOSS)) ==
	            (AIROHA_XEPON_PCS_INT_SYNC_OK |
	             AIROHA_XEPON_PCS_INT_SYNC_LOSS)) {
		u32 sync = airoha_pon_phy_read(xpon,
		                               AIROHA_XEPON_PCS_RX_SYNC_STATUS);

		if (sync & AIROHA_XEPON_PCS_SYNC_OK)
			events &= ~AIROHA_XEPON_PCS_INT_SYNC_LOSS;
		else
			events &= ~AIROHA_XEPON_PCS_INT_SYNC_OK;
	}

	atomic_or(events, &xpon->phy_events);
	xpon->stats.phy_irq_count++;
	if (events & AIROHA_XEPON_PCS_INT_SYNC_OK)
		xpon->stats.phy_sync_count++;
	if (events & AIROHA_XEPON_PCS_INT_SYNC_LOSS)
		xpon->stats.phy_lof_count++;
	if (events & AIROHA_XEPON_PCS_INT_LASER_LOSS)
		xpon->stats.phy_los_count++;
	if (events & (AIROHA_XEPON_PCS_INT_LASER_LOSS |
	              AIROHA_XEPON_PCS_INT_NO_LASER_LOSS))
		mod_delayed_work(system_wq, &xpon->link_work, 0);
	else
		queue_delayed_work(system_wq, &xpon->link_work, 0);

	return IRQ_HANDLED;
}

int airoha_xpon_epon_recover_tx(struct airoha_xpon *xpon)
{
	struct airoha_pon_frontend_diagnostics diagnostics = {};
	const struct airoha_xpon_mode_info *mode;
	bool reset_forced = READ_ONCE(xpon->epon.frontend_reset_forced);
	bool reload_forced = READ_ONCE(xpon->epon.frontend_reload_forced);
	bool forced = reset_forced || reload_forced;
	int ret;

	if (!xpon->epon.frontend_reset_pending && !forced)
		return 0;

	if (!xpon->tx_armed || !airoha_xpon_mode_is_epon(xpon->active_mode) ||
	    !xpon->optical_signal) {
		xpon->epon.frontend_reset_pending = false;
		xpon->epon.frontend_reset_deferred = false;
		WRITE_ONCE(xpon->epon.frontend_reset_forced, false);
		WRITE_ONCE(xpon->epon.frontend_reload_forced, false);
		return 0;
	}

	if (!forced && xpon->epon.mpcp_state == AIROHA_EPON_MPCP_DENIED) {
		xpon->epon.frontend_reset_pending = false;
		xpon->epon.frontend_reset_deferred = false;
		return 0;
	}

	/*
	 * A registration that survives the wedge epoch proves the burst path
	 * works, even while an earlier recovery is still in cooldown.
	 */
	if (!forced &&
	    xpon->epon.mpcp_state == AIROHA_EPON_MPCP_REGISTERED &&
	    !time_before(jiffies,
	                 xpon->epon.registered_since +
	                         msecs_to_jiffies(
	                                 AIROHA_EPON_TX_WEDGE_EPOCH_MS))) {
		xpon->epon.frontend_reset_pending = false;
		xpon->epon.frontend_reset_deferred = false;
		xpon->epon.registered_timeout_streak = 0;
		xpon->epon.tx_rearm_count = 0;
		return 0;
	}

	/*
	 * Keep the request pending across the cooldown. Consuming it here would
	 * silently drop a recovery the timeout path has already asked for.
	 */
	if (!forced && time_before(jiffies, xpon->epon.frontend_reset_after))
		return 0;

	/*
	 * Give one active post-cooldown registration a bounded observation
	 * window so a stale request does not tear down a healthy new LLID.
	 * If that registration still times out and the worker wakes up after a
	 * later registration, recover without deferring a second time.
	 */
	if (!forced && xpon->epon.mpcp_state == AIROHA_EPON_MPCP_REGISTERED) {
		if (!xpon->epon.frontend_reset_deferred) {
			xpon->epon.frontend_reset_deferred = true;
			xpon->epon.frontend_reset_defer_epoch =
				xpon->epon.registration_epoch;
			return 0;
		}
		if (xpon->epon.frontend_reset_defer_epoch ==
		    xpon->epon.registration_epoch)
			return 0;
	}

	xpon->epon.frontend_reset_pending = false;
	xpon->epon.frontend_reset_deferred = false;
	WRITE_ONCE(xpon->epon.frontend_reset_forced, false);
	WRITE_ONCE(xpon->epon.frontend_reload_forced, false);

	mode = airoha_xpon_mode_info(xpon->active_mode);
	if (!mode)
		return -EOPNOTSUPP;

	/* Best-effort telemetry for the log; providers without it report none. */
	airoha_pon_frontend_get_diagnostics(xpon->frontend, &diagnostics);

	dev_warn(xpon->dev,
	         "EPON burst path wedged: %u registered timeouts, %u unanswered Register Requests (llid=0x%04x state=%u int=0x%08x dsc=0x%08x rx_mpcp=%u rx_oam=%u tx_bias=0x%04x tx_power=0x%04x); recovering the burst path\n",
	         xpon->epon.registered_timeout_streak,
	         xpon->epon.requests_since_message, xpon->epon.llid,
	         xpon->epon.mpcp_state,
	         airoha_epon_read(xpon, AIROHA_EPON_INT_STATUS),
	         airoha_epon_read(xpon, AIROHA_EPON_LLID_DISCOVERY_CTRL),
	         airoha_epon_read(xpon, AIROHA_EPON_RX_MPCP_COUNT),
	         airoha_epon_read(xpon, AIROHA_EPON_RX_OAM_COUNT),
	         diagnostics.tx_bias, diagnostics.tx_power);

	airoha_xpon_epon_stop_rx(xpon);

	/*
	 * Stage 1: repeat the gate-off/prepare/gate-on cycle without touching
	 * the firmware. Measured on this hardware, that restores a wedged line
	 * every time, while reloading the MD32 images brings the line back dark
	 * about one attempt in five, so the reload is only the escalation.
	 * The frontend re-commits the calibration itself when the chip does not
	 * report TX ready afterwards, which covers the same fault one second
	 * after the gate opens instead of three MPCP periods later.
	 */
	if (!reload_forced &&
	    xpon->epon.tx_rearm_count < AIROHA_EPON_TX_REARM_ATTEMPTS) {
		xpon->epon.tx_rearm_count++;
		ret = airoha_pon_frontend_prepare(xpon->frontend,
		                                  mode->frontend_mode);
		if (ret) {
			dev_err(xpon->dev,
			        "re-arming the EPON burst path failed: %d\n",
			        ret);
			xpon->epon.frontend_reset_after =
				jiffies + msecs_to_jiffies(
				AIROHA_EPON_TX_REARM_RETRY_MS);
			return ret;
		}

		xpon->epon.registered_timeout_streak = 0;
		xpon->epon.requests_since_message = 0;
		xpon->epon.frontend_reset_after =
			jiffies + msecs_to_jiffies(AIROHA_EPON_TX_REARM_RETRY_MS);

		ret = airoha_xpon_epon_start_rx(xpon);
		if (ret)
			return ret;

		dev_info(xpon->dev,
		         "EPON burst path re-armed (%u of %u) without reloading the optical firmware\n",
		         xpon->epon.tx_rearm_count,
		         AIROHA_EPON_TX_REARM_ATTEMPTS);
		return 0;
	}

	/*
	 * Stage 2: reload the frontend firmware. Providers without one cannot
	 * reload anything, and the PCS restart below is the only recovery they
	 * have.
	 */
	ret = airoha_pon_frontend_reset(xpon->frontend);
	if (ret == -EOPNOTSUPP) {
		dev_warn(xpon->dev,
		         "optical frontend cannot reload firmware; restarting the PCS only\n");
		ret = 0;
	} else if (!ret) {
		xpon->epon.frontend_reset_count++;
		ret = airoha_pon_frontend_prepare(xpon->frontend,
		                                  mode->frontend_mode);
	}

	if (ret) {
		dev_err(xpon->dev, "optical frontend reload failed: %d\n", ret);
		xpon->epon.frontend_reset_after =
			jiffies + msecs_to_jiffies(AIROHA_EPON_TX_WEDGE_RETRY_MS);
		return ret;
	}

	xpon->epon.registered_timeout_streak = 0;
	xpon->epon.requests_since_message = 0;
	xpon->epon.tx_rearm_count = 0;
	xpon->epon.frontend_reset_after =
		jiffies + msecs_to_jiffies(AIROHA_EPON_TX_WEDGE_RETRY_MS);

	ret = airoha_xpon_epon_start_rx(xpon);
	if (ret)
		return ret;

	/* PCS sync restarts the MAC epoch; advance() re-arms the burst gate. */
	dev_info(xpon->dev,
	         "optical frontend reloaded (%u), restarting EPON line sync\n",
	         xpon->epon.frontend_reset_count);
	return 0;
}

int airoha_xpon_epon_advance(struct airoha_xpon *xpon, u32 phy_events,
                             unsigned long *delay)
{
	bool synced = airoha_xpon_epon_pcs_synced(xpon);
	bool full_reinit;
	unsigned long deadline;
	int ret;

	if (xpon->epon.mpcp_state == AIROHA_EPON_MPCP_DENIED) {
		if (time_before(jiffies, xpon->epon.denied_until))
			return 0;
		dev_info(xpon->dev,
		         "EPON registration deny interval expired\n");
		airoha_xpon_epon_reset_registration(xpon);
	}

	if (synced) {
		xpon->epon.sync_loss_since = 0;
		if (xpon->epon.pcs_synced)
			return 0;
		xpon->epon.pcs_synced = true;
		dev_info(xpon->dev,
		         "EPON PCS synchronized: PHY events=0x%08x\n",
		         phy_events);
		xpon->lifecycle = AIROHA_XPON_PROTOCOL_ACTIVATING;
		ret = airoha_xpon_epon_start_mac(xpon);
		if (ret)
			xpon->epon.pcs_synced = false;
		return ret;
	}
	if (xpon->epon.pcs_synced) {
		xpon->epon.pcs_synced = false;
		xpon->epon.sync_loss_count++;
		dev_warn_ratelimited(
			xpon->dev,
			"EPON PCS synchronization lost: PHY events=0x%08x\n",
			phy_events);
	}
	xpon->lifecycle = AIROHA_XPON_WAIT_LINE_SYNC;
	if (!xpon->epon.sync_loss_since)
		xpon->epon.sync_loss_since = jiffies;
	deadline = xpon->epon.sync_loss_since +
	           msecs_to_jiffies(AIROHA_XPON_NO_SYNC_RECOVERY_MS);
	if (time_before(jiffies, deadline)) {
		if (time_before(deadline, jiffies + *delay))
			*delay = deadline - jiffies;
		return 0;
	}

	airoha_xpon_epon_stop_rx(xpon);
	xpon->epon.recovery_count++;
	full_reinit = xpon->epon.recovery_count % 5 == 0;
	if (full_reinit) {
		xpon->pcs_profile_valid = false;
		xpon->epon.full_reinit_count++;
		dev_warn_ratelimited(
			xpon->dev,
			"EPON PCS remains unsynchronized; running full PMA initialization (recovery %u)\n",
			xpon->epon.recovery_count);
	} else {
		dev_warn_ratelimited(
			xpon->dev,
			"EPON PCS remains unsynchronized; running short PMA retrain (recovery %u)\n",
			xpon->epon.recovery_count);
	}

	ret = airoha_xpon_epon_start_rx(xpon);
	if (!ret)
		xpon->last_start_error = 0;
	return ret;
}
