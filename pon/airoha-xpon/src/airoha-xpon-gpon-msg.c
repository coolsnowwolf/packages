// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (C) 2026 John Crispin <john@phrozen.org> */

#include <linux/errno.h>
#include <linux/string.h>
#include "airoha-xpon-gpon-msg.h"

/**
 * gpon_ploam_build() - lay out a GPON body without its BIP-8
 * @buf: destination for the twelve standard body octets
 * @len: available space
 * @msg: header and content to send
 *
 * The caller owns FIFO ordering, BIP-8 and protocol policy.
 *
 * Return: GPON_PLOAM_BODY_LEN, or -ENOSPC without modifying @buf.
 */
int gpon_ploam_build(void *buf, size_t len, const struct gpon_ploam_msg *msg)
{
	u8 *body = buf;

	if (len < GPON_PLOAM_BODY_LEN)
		return -ENOSPC;

	body[0] = msg->onu_id;
	body[1] = msg->msg_id;
	memcpy(body + 2, msg->content, GPON_PLOAM_CONTENT_LEN);

	return GPON_PLOAM_BODY_LEN;
}

/**
 * gpon_ploam_parse() - read a GPON body without its BIP-8
 * @buf: standard body bytes, after the MAC checked BIP-8
 * @len: available bytes
 * @msg: decoded header and content
 *
 * Return: 0, or -ENOSPC without modifying @msg.
 */
int gpon_ploam_parse(const void *buf, size_t len, struct gpon_ploam_msg *msg)
{
	const u8 *body = buf;

	if (len < GPON_PLOAM_BODY_LEN)
		return -ENOSPC;

	msg->onu_id = body[0];
	msg->msg_id = body[1];
	memcpy(msg->content, body + 2, GPON_PLOAM_CONTENT_LEN);

	return 0;
}
