// SPDX-License-Identifier: GPL-2.0-only
/* AN7581 G.984 MAC and GEPON PHY transport. */
#include <linux/airoha-eth.h>
#include <linux/delay.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/interrupt.h>
#include <linux/iopoll.h>
#include <linux/random.h>
#include "airoha-xpon-private.h"
#include "airoha-xpon-gpon.h"
#include "airoha-xpon-gpon-ploam.h"
#include "airoha-xpon-omci.h"

#define GPON_ONU_ID		0x000
#define GPON_CONFIG		0x004
#define GPON_IRQ_STATUS		0x008
#define GPON_IRQ_ENABLE		0x00c
#define GPON_TCONT_BASE		0x020
#define GPON_GEM_COMMAND	0x040
#define GPON_GEM_STATUS		0x044
#define GPON_OMCC		0x048
#define GPON_TX_FIFO_STATUS	0x050
#define GPON_TX_FIFO		0x054
#define GPON_RX_FIFO_STATUS	0x058
#define GPON_RX_FIFO		0x05c
#define GPON_KEY_SWITCH		0x060
#define GPON_SHADOW_KEY		0x074
#define GPON_GUARD		0x094
#define GPON_PREAMBLE_12	0x098
#define GPON_PREAMBLE_3		0x09c
#define GPON_DELIMITER		0x0a0
#define GPON_PRE_DELAY		0x0a4
#define GPON_EQD		0x0a8
#define GPON_VENDOR		0x0b0
#define GPON_VENDOR_SERIAL	0x0b4
#define GPON_SN_CONFIG		0x0b8
#define GPON_ACTIVATION		0x0bc
#define GPON_MBI		0x160

#define GPON_IRQ_RX_PLOAM	BIT(0)
#define GPON_MBI_STOP		(BIT(0) | BIT(8))
#define GPON_ID_VALID		BIT(15)
#define GPON_OMCC_VALID		BIT(16)
#define GPON_US_FEC		BIT(16)
#define GPON_GEM_WRITE		BIT(31)
#define GPON_GEM_DONE		BIT(31)
#define GPON_GEM_VALID		BIT(16)
#define GPON_GEM_ENCRYPT	BIT(17)
#define GPON_GEM_STATUS_VALID	BIT(0)
#define GPON_GEM_STATUS_CRYPT	BIT(1)
#define GPON_GEM_ID		GENMASK(11, 0)
#define GPON_FIFO_COUNT		GENMASK(7, 0)
#define GPON_TCONT_COUNT	16
#define GPON_RX_BUDGET		32

#define GPON_PHY_BURST		0x108
#define GPON_PHY_BIT_DELAY	0x110
#define GPON_PHY_MODE		0x124
#define GPON_PHY_SETTINGS	0x138
#define GPON_PHY_RX_STATUS	0x21c
#define GPON_PHY_COUNTER_ENABLE 0x230
#define GPON_PHY_COUNTER_CTRL   0x234
#define GPON_PHY_BIP_COUNTER    0x24c
#define GPON_PHY_PREAMBLE	0x400
#define GPON_PHY_DELIMITER	0x404
#define GPON_PHY_EXT_PREAMBLE	0x408
#define GPON_PHY_STATUS		0x5e0
#define GPON_PHY_IRQ_ENABLE	0x5f0
#define GPON_PHY_IRQ_CLEAR	0x5f4

static u32 gpon_read(struct airoha_xpon *xpon, u32 reg)
{
	return readl(xpon->gpon_base + reg);
}

static void gpon_write(struct airoha_xpon *xpon, u32 reg, u32 value)
{
	writel(value, xpon->gpon_base + reg);
}

int airoha_xpon_gpon_set_tcont(struct airoha_xpon *xpon, u8 index,
			      u16 alloc_id, bool valid)
{
	u32 shift = (index & 1) * 16;
	u32 reg = GPON_TCONT_BASE + (index / 2) * sizeof(u32);
	u32 value;

	if (index >= GPON_TCONT_COUNT || (valid && alloc_id > GPON_GEM_ID))
		return -EINVAL;

	value = gpon_read(xpon, reg) & ~(0xffffU << shift);
	if (valid)
		value |= (alloc_id | GPON_ID_VALID) << shift;
	gpon_write(xpon, reg, value);
	return 0;
}

int airoha_xpon_gpon_get_tcont(struct airoha_xpon *xpon, u8 index,
			      u16 *alloc_id, bool *valid)
{
	u32 value;

	/* The shared XG-PON allocator scans 32 slots. Reserve the upper half. */
	if (index >= GPON_TCONT_COUNT) {
		*alloc_id = U16_MAX;
		*valid = true;
		return 0;
	}

	value = gpon_read(xpon, GPON_TCONT_BASE + (index / 2) * sizeof(u32));
	value >>= (index & 1) * 16;
	*alloc_id = value & GPON_GEM_ID;
	*valid = !!(value & GPON_ID_VALID);
	return 0;
}

int airoha_xpon_gpon_set_gem(struct airoha_xpon *xpon, u16 id,
			    bool valid, bool encrypted)
{
	u32 command = GPON_GEM_WRITE | id;
	u32 value;
	int ret;

	if (id > GPON_GEM_ID)
		return -EINVAL;
	if (valid)
		command |= GPON_GEM_VALID;
	if (valid && encrypted)
		command |= GPON_GEM_ENCRYPT;
	gpon_write(xpon, GPON_GEM_COMMAND, command);
	udelay(1);
	ret = readl_poll_timeout(xpon->gpon_base + GPON_GEM_STATUS, value,
				 value & GPON_GEM_DONE, 1, 3000);
	if (ret)
		return ret;

	gpon_write(xpon, GPON_GEM_COMMAND, id);
	udelay(1);
	ret = readl_poll_timeout(xpon->gpon_base + GPON_GEM_STATUS, value,
				 value & GPON_GEM_DONE, 1, 3000);
	if (ret)
		return ret;
	if (!!(value & GPON_GEM_STATUS_VALID) != valid ||
	    !!(value & GPON_GEM_STATUS_CRYPT) != (valid && encrypted))
		return -EIO;
	return 0;
}

static void gpon_send(void *priv, const struct airoha_ploam_msg *msg, int copies)
{
	struct airoha_xpon *xpon = priv;
	u32 available;
	int i;

	while (copies-- > 0 && READ_ONCE(xpon->tx_armed) &&
	       !READ_ONCE(xpon->stopping)) {
		if (readl_poll_timeout(xpon->gpon_base + GPON_TX_FIFO_STATUS,
				       available,
				       (available & GPON_FIFO_COUNT) >= AIROHA_GPON_PLOAM_WORDS,
				       1, 3000))
			return;
		for (i = 0; i < AIROHA_GPON_PLOAM_WORDS; i++)
			gpon_write(xpon, GPON_TX_FIFO, msg->value[i]);
	}
}

static void gpon_onu_id(void *priv, u8 id)
{
	struct airoha_xpon *xpon = priv;

	gpon_write(xpon, GPON_ONU_ID, GPON_ID_VALID | id);
	airoha_xpon_gpon_set_tcont(xpon, 0, id, true);
	xpon->onu_id = id;
}

static void gpon_eqd(void *priv, u32 bytes, u32 bits)
{
	struct airoha_xpon *xpon = priv;

	gpon_write(xpon, GPON_EQD, bytes);
	airoha_pon_phy_update_bits(xpon, GPON_PHY_BIT_DELAY,
				   GENMASK(22, 19) | BIT(23), bits << 19 | BIT(23));
	xpon->eqd = bytes + bits;
}

static void gpon_adjust_eqd(void *priv, u32 eqd)
{
	gpon_eqd(priv, eqd & ~7U, eqd & 7U);
}

static void gpon_fec(void *priv)
{
	struct airoha_xpon *xpon = priv;

	gpon_write(xpon, GPON_CONFIG, gpon_read(xpon, GPON_CONFIG) | GPON_US_FEC);
}

static int gpon_overhead(void *priv, u8 guard, u8 t1, u8 t2, u8 t3,
			 const u8 delimiter[3], bool delayed, u16 delay)
{
	struct airoha_xpon *xpon = priv;
	u32 pattern = (u32)delimiter[0] << 16 | (u32)delimiter[1] << 8 |
		      delimiter[2];
	int ret;

	if (READ_ONCE(xpon->stopping))
		return -ENETDOWN;

	airoha_pon_phy_write(xpon, GPON_PHY_PREAMBLE,
			     (u32)t3 << 24 | (u32)t2 << 16 | (u32)t1 << 8 | guard);
	airoha_pon_phy_write(xpon, GPON_PHY_DELIMITER, (u32)guard << 24 | pattern);
	gpon_write(xpon, GPON_GUARD, guard);
	gpon_write(xpon, GPON_PREAMBLE_12, (u32)t1 << 16 | t2);
	gpon_write(xpon, GPON_DELIMITER, pattern);
	gpon_write(xpon, GPON_PRE_DELAY, (delayed ? BIT(31) : 0) | delay);

	ret = airoha_pon_frontend_set_tx_enable(xpon->frontend, true);
	if (!ret)
		WRITE_ONCE(xpon->tx_armed, true);
	return ret;
}

static void gpon_extended_preamble(void *priv, u8 activation, u8 operation)
{
	struct airoha_xpon *xpon = priv;
	u32 value = (u32)operation << 8 | activation;

	airoha_pon_phy_update_bits(xpon, GPON_PHY_EXT_PREAMBLE, GENMASK(15, 0),
				   value);
	gpon_write(xpon, GPON_PREAMBLE_3, value);
}

static void gpon_switch_key(void *priv, u32 superframe)
{
	gpon_write(priv, GPON_KEY_SWITCH, superframe & GENMASK(29, 0));
}

static void gpon_new_key(void *priv)
{
	struct airoha_xpon *xpon = priv;
	u8 key[16];
	int i;

	get_random_bytes(key, sizeof(key));
	for (i = 0; i < 4; i++)
		gpon_write(xpon, GPON_SHADOW_KEY + i * sizeof(u32),
			   airoha_xpon_bytes_to_u32(key + i * sizeof(u32)));
	ploam_set_aes_key(xpon->gpon_ploam, key);
	memzero_explicit(key, sizeof(key));
}

static void gpon_ber_interval(void *priv, u32 interval)
{
	struct airoha_xpon *xpon = priv;

	xpon->gpon_ber_interval = interval;
	xpon->gpon_ber_due = jiffies + msecs_to_jiffies(interval);
}

static int gpon_set_omcc(void *priv, u16 id, bool valid)
{
	struct airoha_xpon *xpon = priv;
	u16 previous = xpon->gpon_omcc;
	int ret;

	if (valid) {
		ret = airoha_xpon_gpon_set_gem(xpon, id, true, false);
		if (ret)
			return ret;
	}
	gpon_write(xpon, GPON_OMCC, valid ? GPON_OMCC_VALID | id : 0);
	WRITE_ONCE(xpon->gpon_omcc, valid ? id : U16_MAX);
	airoha_xpon_omci_set_link(xpon->omci, valid && xpon->tx_armed,
				  xpon->gpon_omcc, 0);
	if (previous != U16_MAX && previous != xpon->gpon_omcc)
		return airoha_xpon_gpon_set_gem(xpon, previous, false, false);
	return 0;
}

static void gpon_encryption(void *priv, u16 id, u8 mode)
{
	struct airoha_xpon *xpon = priv;

	if (id != xpon->gpon_omcc)
		airoha_xpon_gpon_set_gem(xpon, id, true, mode == 1);
}

static void gpon_alloc_id(void *priv, u16 alloc_id, bool allocate)
{
	struct airoha_xpon *xpon = priv;
	u8 index, free_slot = GPON_TCONT_COUNT;

	for (index = 1; index < GPON_TCONT_COUNT; index++) {
		u16 mapped_id;
		bool valid;

		airoha_xpon_gpon_get_tcont(xpon, index, &mapped_id, &valid);
		if (valid && mapped_id == alloc_id) {
			if (!allocate)
				airoha_xpon_gpon_set_tcont(xpon, index, alloc_id, false);
			return;
		}
		if (!valid && free_slot == GPON_TCONT_COUNT)
			free_slot = index;
	}
	if (allocate && free_slot < GPON_TCONT_COUNT) {
		airoha_xpon_gpon_set_tcont(xpon, free_slot, alloc_id, true);
		atomic_set(&xpon->data_path_retry_pending, 1);
	}
}

static void gpon_state(void *priv, enum gpon_state state)
{
	struct airoha_xpon *xpon = priv;

	if (state == GPON_O1_INITIAL || state == GPON_O2_STANDBY ||
	    state == GPON_O6_POPUP || state == GPON_O7_EMERGENCY_STOP) {
		WRITE_ONCE(xpon->tx_armed, false);
		airoha_pon_frontend_set_tx_enable(xpon->frontend, false);
		airoha_xpon_omci_set_link(xpon->omci, false, U16_MAX, 0);
		airoha_xpon_set_data_path_link(xpon, false);
		xpon->service_ready = false;
	}
	gpon_write(xpon, GPON_ACTIVATION, state);
	xpon->onu_state = (enum airoha_xgpon_onu_state)state;
	xpon->lifecycle = state == GPON_O5_OPERATION ?
			  AIROHA_XPON_OPERATIONAL : AIROHA_XPON_PROTOCOL_ACTIVATING;
	if (state == GPON_O5_OPERATION && !xpon->tx_armed) {
		if (READ_ONCE(xpon->stopping) ||
		    airoha_pon_frontend_set_tx_enable(xpon->frontend, true)) {
			atomic_set(&xpon->mac_restart_pending, 1);
			return;
		}
		WRITE_ONCE(xpon->tx_armed, true);
		airoha_xpon_omci_set_link(xpon->omci, xpon->gpon_omcc != U16_MAX,
					  xpon->gpon_omcc, 0);
		airoha_xpon_set_data_path_link(xpon, xpon->data_path.configured);
	}
	if (state == GPON_O5_OPERATION) {
		airoha_pon_phy_update_bits(xpon, GPON_PHY_COUNTER_ENABLE, BIT(1), BIT(1));
		airoha_pon_phy_write(xpon, GPON_PHY_COUNTER_CTRL, BIT(3));
	}
	if (state == GPON_O3_SERIAL_NUMBER || state == GPON_O6_POPUP)
		xpon->gpon_deadline = jiffies +
			msecs_to_jiffies(state == GPON_O6_POPUP ? 100 : 10000);
	else if (state != GPON_O4_RANGING)
		xpon->gpon_deadline = 0;
	airoha_xpon_leds_update(xpon);
}

static void gpon_deactivate(void *priv)
{
	struct airoha_xpon *xpon = priv;

	atomic_set(&xpon->mac_restart_pending, 1);
	mod_delayed_work(system_wq, &xpon->link_work, 0);
}

static const struct ploam_ops gpon_ops = {
	.send_upstream = gpon_send,
	.set_onu_id = gpon_onu_id,
	.set_eqd_o4 = gpon_eqd,
	.adjust_eqd_o5 = gpon_adjust_eqd,
	.enable_us_fec = gpon_fec,
	.set_overhead = gpon_overhead,
	.set_t3_preamble = gpon_extended_preamble,
	.set_key_switch_time = gpon_switch_key,
	.request_new_key = gpon_new_key,
	.set_ber_interval = gpon_ber_interval,
	.set_omci_gem = gpon_set_omcc,
	.set_gem_encryption = gpon_encryption,
	.set_alloc_id = gpon_alloc_id,
	.state_changed = gpon_state,
	.deactivate = gpon_deactivate,
};

static void gpon_free(void *priv)
{
	struct airoha_xpon *xpon = priv;

	ploam_free(xpon->gpon_ploam);
}

int airoha_xpon_gpon_init(struct platform_device *pdev, struct airoha_xpon *xpon)
{
	static const u8 serial[8], password[10];

	if (!of_machine_is_compatible("gemtek,xg2010g-chainloader") ||
	    !airoha_pon_frontend_supports(xpon->frontend,
					  AIROHA_PON_FRONTEND_MODE_GPON))
		return 0;

	xpon->gpon_base = devm_platform_ioremap_resource_byname(pdev, "gpon");
	if (IS_ERR(xpon->gpon_base))
		return PTR_ERR(xpon->gpon_base);
	xpon->gpon_omcc = U16_MAX;
	xpon->gpon_ploam = ploam_alloc(&gpon_ops, xpon, serial, password);
	if (!xpon->gpon_ploam)
		return -ENOMEM;
	return devm_add_action_or_reset(xpon->dev, gpon_free, xpon);
}

void airoha_xpon_gpon_mask_irqs(struct airoha_xpon *xpon)
{
	if (!xpon->gpon_base)
		return;

	gpon_write(xpon, GPON_IRQ_ENABLE, 0);
	airoha_pon_phy_write(xpon, GPON_PHY_IRQ_ENABLE, 0);
}

static void gpon_reset(struct airoha_xpon *xpon)
{
	unsigned int i;

	gpon_state(xpon, GPON_O1_INITIAL);
	gpon_set_omcc(xpon, 0, false);
	airoha_eth_pon_replace_flows(xpon->pon_netdev, NULL, 0);
	for (i = 0; i < xpon->data_path.count; i++)
		airoha_xpon_gpon_set_gem(xpon, xpon->data_path.entries[i].gem_id,
					false, false);
	memset(&xpon->data_path, 0, sizeof(xpon->data_path));
	for (i = 0; i < GPON_TCONT_COUNT; i++)
		airoha_xpon_gpon_set_tcont(xpon, i, 0, false);
	ploam_reset(xpon->gpon_ploam);
	xpon->onu_id = AIROHA_XGPON_BROADCAST_ID;
	xpon->eqd = 0;
	xpon->gpon_ber_interval = 0;
	gpon_write(xpon, GPON_ONU_ID, GPON_PLOAM_ONU_UNASSIGNED);
	gpon_write(xpon, GPON_CONFIG, gpon_read(xpon, GPON_CONFIG) & ~GPON_US_FEC);
	gpon_write(xpon, GPON_PRE_DELAY, 0);
	gpon_write(xpon, GPON_EQD, 0);
}

int airoha_xpon_gpon_start_rx(struct airoha_xpon *xpon)
{
	const struct airoha_xpon_identity *identity = &xpon->identity.active_identity;
	int ret;

	airoha_xpon_gpon_mask_irqs(xpon);
	airoha_pon_phy_update_bits(xpon, GPON_PHY_MODE, BIT(31), BIT(31));
	airoha_pon_phy_update_bits(xpon, GPON_PHY_BURST, BIT(5), 0);
	airoha_pon_phy_write(xpon, GPON_PHY_SETTINGS,
			     xpon->frontend_link.gepon_xpon_setting);
	ret = airoha_pcs_pon_config_rx(xpon->pcs, AIROHA_PCS_PON_MODE_GPON,
				      xpon->frontend_link.pma_xpon_setting0,
				      xpon->frontend_link.pma_xpon_setting1);
	if (ret)
		return ret;

	xpon->pcs_profile = AIROHA_PCS_PON_MODE_GPON;
	xpon->pcs_profile_valid = true;
	gpon_write(xpon, GPON_MBI, gpon_read(xpon, GPON_MBI) & ~GPON_MBI_STOP);
	gpon_reset(xpon);
	ploam_set_identity(xpon->gpon_ploam, identity->serial_number,
			   identity->registration_id);
	gpon_write(xpon, GPON_VENDOR, airoha_xpon_bytes_to_u32(identity->serial_number));
	gpon_write(xpon, GPON_VENDOR_SERIAL,
		   airoha_xpon_bytes_to_u32(identity->serial_number + 4));
	gpon_write(xpon, GPON_SN_CONFIG,
		   (gpon_read(xpon, GPON_SN_CONFIG) &
		    ~(GENMASK(31, 24) | GENMASK(11, 0))) | (10U << 24));

	gpon_write(xpon, GPON_IRQ_STATUS, U32_MAX);
	xpon->rx_active = true;
	xpon->mac_initialized = true;
	xpon->lifecycle = AIROHA_XPON_WAIT_LINE_SYNC;
	xpon->stats.rx_start_count++;
	return 0;
}

void airoha_xpon_gpon_stop_rx(struct airoha_xpon *xpon)
{
	airoha_xpon_gpon_mask_irqs(xpon);
	gpon_reset(xpon);
	gpon_write(xpon, GPON_MBI, gpon_read(xpon, GPON_MBI) | GPON_MBI_STOP);
	airoha_pcs_pon_stop_rx(xpon->pcs);
	xpon->pcs_profile_valid = false;
	xpon->rx_active = false;
	xpon->mac_initialized = false;
}

bool airoha_xpon_gpon_los(struct airoha_xpon *xpon)
{
	return !!(airoha_pon_phy_read(xpon, GPON_PHY_STATUS) & BIT(0));
}

static void gpon_drain(struct airoha_xpon *xpon)
{
	struct airoha_ploam_msg message;
	unsigned int received;
	int i;

	for (received = 0; received < GPON_RX_BUDGET; received++) {
		if ((gpon_read(xpon, GPON_RX_FIFO_STATUS) & GPON_FIFO_COUNT) <
		    AIROHA_GPON_PLOAM_WORDS)
			break;
		for (i = 0; i < AIROHA_GPON_PLOAM_WORDS; i++)
			message.value[i] = gpon_read(xpon, GPON_RX_FIFO);
		ploam_handle_downstream(xpon->gpon_ploam, &message);
		if (atomic_read(&xpon->mac_restart_pending))
			break;
	}
}

irqreturn_t airoha_xpon_gpon_irq(struct airoha_xpon *xpon)
{
	u32 pending = gpon_read(xpon, GPON_IRQ_STATUS);

	if (!(pending & GPON_IRQ_RX_PLOAM))
		return IRQ_NONE;
	gpon_write(xpon, GPON_IRQ_STATUS, pending);
	mutex_lock(&xpon->state_lock);
	if (xpon->mac_initialized && !xpon->stopping)
		gpon_drain(xpon);
	mutex_unlock(&xpon->state_lock);
	return IRQ_HANDLED;
}

bool airoha_xpon_gpon_synced(struct airoha_xpon *xpon)
{
	return xpon->rx_active &&
	       (airoha_pon_phy_read(xpon, GPON_PHY_RX_STATUS) & 0xf) == 0xa;
}

void airoha_xpon_gpon_advance(struct airoha_xpon *xpon, unsigned long *delay)
{
	enum gpon_state state = ploam_get_state(xpon->gpon_ploam);
	bool sync = airoha_xpon_gpon_synced(xpon);

	if (atomic_xchg(&xpon->mac_restart_pending, 0) ||
	    (xpon->gpon_deadline && time_after_eq(jiffies, xpon->gpon_deadline))) {
		airoha_xpon_gpon_mask_irqs(xpon);
		gpon_reset(xpon);
		state = GPON_O1_INITIAL;
	}
	if (!sync) {
		if (state == GPON_O5_OPERATION)
			ploam_notify_los(xpon->gpon_ploam);
		if (state == GPON_O6_POPUP || state == GPON_O5_OPERATION)
			*delay = msecs_to_jiffies(20);
		return;
	}
	if (state == GPON_O1_INITIAL) {
		ploam_start(xpon->gpon_ploam);
		gpon_write(xpon, GPON_IRQ_ENABLE, GPON_IRQ_RX_PLOAM);
		gpon_drain(xpon);
	}
	/* Poll as a fallback for FIFO entries that arrived while IRQ was masked. */
	if (state != GPON_O1_INITIAL)
		gpon_drain(xpon);
	if (state == GPON_O5_OPERATION && xpon->gpon_ber_interval &&
	    time_after_eq(jiffies, xpon->gpon_ber_due)) {
		u32 count;

		airoha_pon_phy_write(xpon, GPON_PHY_COUNTER_CTRL, BIT(2));
		count = airoha_pon_phy_read(xpon, GPON_PHY_BIP_COUNTER);
		airoha_pon_phy_write(xpon, GPON_PHY_COUNTER_CTRL, BIT(3));
		ploam_notify_ber(xpon->gpon_ploam, count);
		xpon->gpon_ber_due = jiffies + msecs_to_jiffies(xpon->gpon_ber_interval);
	}
	if (atomic_xchg(&xpon->data_path_retry_pending, 0))
		airoha_xpon_retry_data_paths(xpon);
}
