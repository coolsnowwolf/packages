/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_XPON_GPON_H
#define _AIROHA_XPON_GPON_H

#include <linux/interrupt.h>

struct airoha_xpon;
struct platform_device;

int airoha_xpon_gpon_init(struct platform_device *pdev, struct airoha_xpon *xpon);
void airoha_xpon_gpon_mask_irqs(struct airoha_xpon *xpon);
int airoha_xpon_gpon_start_rx(struct airoha_xpon *xpon);
void airoha_xpon_gpon_stop_rx(struct airoha_xpon *xpon);
void airoha_xpon_gpon_advance(struct airoha_xpon *xpon, unsigned long *delay);
bool airoha_xpon_gpon_synced(struct airoha_xpon *xpon);
bool airoha_xpon_gpon_los(struct airoha_xpon *xpon);
irqreturn_t airoha_xpon_gpon_irq(struct airoha_xpon *xpon);
int airoha_xpon_gpon_set_tcont(struct airoha_xpon *xpon, u8 index,
			      u16 alloc_id, bool valid);
int airoha_xpon_gpon_get_tcont(struct airoha_xpon *xpon, u8 index,
			      u16 *alloc_id, bool *valid);
int airoha_xpon_gpon_set_gem(struct airoha_xpon *xpon, u16 id, bool valid,
			    bool encrypted);

#endif
