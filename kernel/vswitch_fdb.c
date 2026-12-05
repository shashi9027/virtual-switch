// SPDX-License-Identifier: GPL-2.0
/* vswitch_fdb.c — Forwarding Database: MAC learning + ageing */

#include <linux/module.h>
#include <linux/slab.h>
#include <linux/jhash.h>
#include <linux/jiffies.h>
#include "vswitch.h"

void vswitch_fdb_learn(struct vswitch *sw, const u8 *mac,
                       struct vswitch_port *port)
{
    struct fdb_entry *f;
    u32 key = jhash(mac, ETH_ALEN, 0);
    unsigned long flags;

    spin_lock_irqsave(&sw->fdb_lock, flags);
    hash_for_each_possible(sw->fdb, f, hnode, key) {
        if (ether_addr_equal(f->mac, mac)) {
            f->port    = port;
            f->updated = jiffies;
            goto out;
        }
    }
    f = kmalloc(sizeof(*f), GFP_ATOMIC);
    if (!f) goto out;
    ether_addr_copy(f->mac, mac);
    f->port    = port;
    f->updated = jiffies;
    hash_add(sw->fdb, &f->hnode, key);
out:
    spin_unlock_irqrestore(&sw->fdb_lock, flags);
}

struct vswitch_port *vswitch_fdb_lookup(struct vswitch *sw, const u8 *mac)
{
    struct fdb_entry *f;
    u32 key = jhash(mac, ETH_ALEN, 0);
    unsigned long flags;
    struct vswitch_port *found = NULL;

    spin_lock_irqsave(&sw->fdb_lock, flags);
    hash_for_each_possible(sw->fdb, f, hnode, key) {
        if (ether_addr_equal(f->mac, mac)) { found = f->port; break; }
    }
    spin_unlock_irqrestore(&sw->fdb_lock, flags);
    return found;
}

void vswitch_fdb_flush(struct vswitch *sw)
{
    struct fdb_entry *f;
    struct hlist_node *tmp;
    int bkt;
    unsigned long flags;

    spin_lock_irqsave(&sw->fdb_lock, flags);
    hash_for_each_safe(sw->fdb, bkt, tmp, f, hnode) {
        hash_del(&f->hnode);
        kfree(f);
    }
    spin_unlock_irqrestore(&sw->fdb_lock, flags);
}

static void fdb_ageing_work(struct timer_list *t)
{
    struct vswitch *sw = from_timer(sw, t, ageing_timer);
    struct fdb_entry *f;
    struct hlist_node *tmp;
    int bkt;
    unsigned long flags;
    unsigned long cutoff = jiffies - msecs_to_jiffies(VSWITCH_FDB_AGEING * 1000);

    spin_lock_irqsave(&sw->fdb_lock, flags);
    hash_for_each_safe(sw->fdb, bkt, tmp, f, hnode) {
        if (time_before(f->updated, cutoff)) {
            hash_del(&f->hnode);
            kfree(f);
        }
    }
    spin_unlock_irqrestore(&sw->fdb_lock, flags);
    mod_timer(&sw->ageing_timer, jiffies + msecs_to_jiffies(30000));
}

void vswitch_fdb_init_timer(struct vswitch *sw)
{
    timer_setup(&sw->ageing_timer, fdb_ageing_work, 0);
    mod_timer(&sw->ageing_timer, jiffies + msecs_to_jiffies(30000));
}

