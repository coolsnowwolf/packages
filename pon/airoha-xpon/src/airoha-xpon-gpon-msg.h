/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 John Crispin <john@phrozen.org> */

#ifndef _AIROHA_XPON_GPON_MSG_H
#define _AIROHA_XPON_GPON_MSG_H

#include <linux/bits.h>
#include <linux/types.h>

/**
 * DOC: PLOAM protocol vocabulary
 *
 * GPON (G.984.3) and XGS-PON (G.9807.1) have different message bodies,
 * identifiers and activation rules. Keep their constants in separate
 * namespaces. Register layouts and recovery policy belong to the driver.
 * These definitions are kernel internal and do not change the xPON UAPI.
 */

/* GPON vocabulary, preserving the existing G.984.3 provider's values. */
#define GPON_PLOAM_CONTENT_LEN		10
#define GPON_PLOAM_ONU_BCAST		0xff
#define GPON_PLOAM_ONU_UNASSIGNED	0xff

/* Downstream PLOAM message type IDs (from ITU-T G.984.3 / vendor ref) */
#define GPON_PLOAM_DOWN_UPSTREAM_OVERHEAD	0x01
#define GPON_PLOAM_DOWN_ASSIGN_ONU_ID		0x03
#define GPON_PLOAM_DOWN_RANGING_TIME		0x04
#define GPON_PLOAM_DOWN_DEACTIVATE_ONU_ID	0x05
#define GPON_PLOAM_DOWN_DISABLE_SN		0x06
#define GPON_PLOAM_DOWN_ENCRYPTED_PORT_ID	0x08
#define GPON_PLOAM_DOWN_REQUEST_PASSWORD	0x09
#define GPON_PLOAM_DOWN_ASSIGN_ALLOC_ID		0x0A
#define GPON_PLOAM_DOWN_POPUP			0x0C
#define GPON_PLOAM_DOWN_REQUEST_KEY		0x0D
#define GPON_PLOAM_DOWN_CONFIGURE_PORT_ID	0x0E
#define GPON_PLOAM_DOWN_PEE			0x0F
#define GPON_PLOAM_DOWN_CHANGE_POWER_LEVEL	0x10
#define GPON_PLOAM_DOWN_PST			0x11
#define GPON_PLOAM_DOWN_BER_INTERVAL		0x12
#define GPON_PLOAM_DOWN_KEY_SWITCHING_TIME	0x13
#define GPON_PLOAM_DOWN_EXTENDED_BURST_LEN	0x14
#define GPON_PLOAM_DOWN_PON_ID			0x15
#define GPON_PLOAM_DOWN_SWIFT_POPUP		0x16
#define GPON_PLOAM_DOWN_RANGING_ADJUSTMENT	0x17
#define GPON_PLOAM_DOWN_SLEEP_ALLOW		0x18
#define GPON_PLOAM_DOWN_MAX_TYPE		0x19

/* Disable_SN mode byte values */
#define GPON_PLOAM_DISABLE_DENIED		0xFF	/* unicast SN → go to O7  */
#define GPON_PLOAM_DISABLE_DENIED_ALL		0xF0	/* all ONUs → O7          */
#define GPON_PLOAM_DISABLE_PARTICIPATE		0x00	/* unicast SN → O2        */
#define GPON_PLOAM_DISABLE_PARTICIPATE_ALL	0x0F	/* all O7 ONUs → O2       */

/* Upstream PLOAM message type IDs */
#define GPON_PLOAM_UP_SERIAL_NUMBER_ONU		0x01
#define GPON_PLOAM_UP_PASSWORD			0x02
#define GPON_PLOAM_UP_DYING_GASP		0x03
#define GPON_PLOAM_UP_NO_MESSAGE		0x04
#define GPON_PLOAM_UP_ENCRYPT_KEY		0x05
#define GPON_PLOAM_UP_PEE			0x06
#define GPON_PLOAM_UP_PST			0x07
#define GPON_PLOAM_UP_REI			0x08
#define GPON_PLOAM_UP_ACK			0x09
#define GPON_PLOAM_UP_SLEEP_REQUEST		0x0A

/**
 * enum gpon_state - ONU activation states per ITU-T G.984.3
 * @GPON_O1_INITIAL: initial state
 * @GPON_O2_STANDBY: standby, waiting for upstream overhead
 * @GPON_O3_SERIAL_NUMBER: serial-number exchange
 * @GPON_O4_RANGING: ranging and equalization delay assignment
 * @GPON_O5_OPERATION: operational state
 * @GPON_O6_POPUP: recovery after loss of signal
 * @GPON_O7_EMERGENCY_STOP: upstream access disabled by the OLT
 */
enum gpon_state {
	GPON_O1_INITIAL		= 1,
	GPON_O2_STANDBY,
	GPON_O3_SERIAL_NUMBER,
	GPON_O4_RANGING,
	GPON_O5_OPERATION,
	GPON_O6_POPUP,
	GPON_O7_EMERGENCY_STOP,
};

/* G.984.3 carries 12 body bytes followed by a hardware-managed BIP-8. */
#define GPON_PLOAM_BODY_LEN	(1 + 1 + GPON_PLOAM_CONTENT_LEN)

/**
 * struct gpon_ploam_msg - decoded GPON PLOAM body
 * @onu_id: eight-bit source or destination ONU-ID
 * @msg_id: upstream or downstream message identifier
 * @content: ten content octets, interpreted by the protocol provider
 *
 * This is independent of a MAC's FIFO representation. There is no sequence
 * number or MIC field in a GPON body. Unknown identifiers are preserved so
 * that the provider can apply its own state and acknowledgment policy.
 */
struct gpon_ploam_msg {
	u8 onu_id;
	u8 msg_id;
	u8 content[GPON_PLOAM_CONTENT_LEN];
};

int gpon_ploam_build(void *buf, size_t len, const struct gpon_ploam_msg *msg);
int gpon_ploam_parse(const void *buf, size_t len, struct gpon_ploam_msg *msg);

#endif
