// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/skbuff.h>
#include <linux/if_ether.h>
#include "vswitch.h"

static void vswitch_send(struct sk_buff *skb, struct vswitch_port *dst)
{
    struct sk_buff *skb2 = skb_clone(skb, GFP_ATOMIC);
    if (!skb2)
        return;

    skb2->dev      = dst->dev;
    skb2->pkt_type = PACKET_OUTGOING;

    if (skb_mac_header(skb2) != skb2->data) {
        int delta = skb2->data - skb_mac_header(skb2);
        skb_push(skb2, delta);
    }

    skb_reset_mac_header(skb2);
    dev_queue_xmit(skb2);
    dst->tx_packets++;
}

static void vswitch_flood(struct vswitch *sw, struct vswitch_port *src,
                          struct sk_buff *skb)
{
    int i;
    for (i = 0; i < sw->num_ports; i++) {
        struct vswitch_port *p = &sw->ports[i];
        if (p == src || !p->dev)
            continue;
        vswitch_send(skb, p);
    }
    kfree_skb(skb);
}

rx_handler_result_t vswitch_handle_frame(struct sk_buff **pskb)
{
    struct sk_buff      *skb = *pskb;
    struct vswitch_port *src_port, *dst_port;
    struct vswitch      *sw;
    struct ethhdr       *eth;

    src_port = rcu_dereference(skb->dev->rx_handler_data);
    if (!src_port)
        return RX_HANDLER_PASS;

    sw = src_port->sw;
    src_port->rx_packets++;

    /* Hand off to VLAN-aware path if enabled */
    if (sw->vlan_enabled)
        return vswitch_vlan_forward(sw, src_port, skb);

    if (unlikely(skb->mac_len < ETH_HLEN))
        goto drop;

    eth = (struct ethhdr *)skb_mac_header(skb);

    vswitch_fdb_learn(sw, eth->h_source, src_port);

    if (is_multicast_ether_addr(eth->h_dest)) {
        vswitch_flood(sw, src_port, skb);
        return RX_HANDLER_CONSUMED;
    }

    dst_port = vswitch_fdb_lookup(sw, eth->h_dest);
    if (!dst_port) {
        vswitch_flood(sw, src_port, skb);
        return RX_HANDLER_CONSUMED;
    }

    if (dst_port == src_port)
        goto drop;

    vswitch_send(skb, dst_port);
    kfree_skb(skb);
    return RX_HANDLER_CONSUMED;

drop:
    kfree_skb(skb);
    return RX_HANDLER_CONSUMED;
}
