// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/skbuff.h>
#include <linux/if_vlan.h>
#include <linux/bitmap.h>
#include "vswitch.h"

/* Exact same working send used in vswitch_rx.c */
static void vlan_send(struct sk_buff *skb, struct vswitch_port *dst)
{
    struct sk_buff *skb2 = skb_clone(skb, GFP_ATOMIC);
    if (!skb2)
        return;

    skb2->dev      = dst->dev;
    skb2->pkt_type = PACKET_OUTGOING;

    if (skb_mac_header(skb2) != skb2->data) {
        int delta = (int)(skb2->data - skb_mac_header(skb2));
        if (delta > 0 && delta <= 18)   /* sanity: max ETH_HLEN+VLAN */
            skb_push(skb2, delta);
    }
    skb_reset_mac_header(skb2);
    dev_queue_xmit(skb2);
    dst->tx_packets++;
}

void vswitch_vlan_init(struct vswitch *sw)
{
    memset(sw->vlan_members, 0, sizeof(sw->vlan_members));
    sw->vlan_enabled = false;
}

int vswitch_vlan_port_add(struct vswitch *sw, u16 vid,
                          int port_idx, bool untagged)
{
    if (vid == 0 || vid >= VSWITCH_MAX_VLANS) return -EINVAL;
    if (port_idx < 0 || port_idx >= sw->num_ports) return -ENODEV;
    set_bit(port_idx, &sw->vlan_members[vid]);
    if (untagged)
        sw->ports[port_idx].pvid = vid;
    return 0;
}

int vswitch_vlan_port_del(struct vswitch *sw, u16 vid, int port_idx)
{
    if (vid == 0 || vid >= VSWITCH_MAX_VLANS) return -EINVAL;
    clear_bit(port_idx, &sw->vlan_members[vid]);
    return 0;
}

bool vswitch_vlan_port_member(struct vswitch *sw, u16 vid, int port_idx)
{
    if (vid == 0 || vid >= VSWITCH_MAX_VLANS) return false;
    return test_bit(port_idx, &sw->vlan_members[vid]);
}

struct sk_buff *vswitch_vlan_untag(struct sk_buff *skb,
                                   struct vswitch_port *port, u16 *vid)
{
    __be16 proto;
    if (!pskb_may_pull(skb, ETH_HLEN + VLAN_HLEN))
        goto native;
    proto = ((struct ethhdr *)skb->data)->h_proto;
    if (proto == htons(ETH_P_8021Q) || proto == htons(ETH_P_8021AD)) {
        struct vlan_hdr *vh = (struct vlan_hdr *)(skb->data + ETH_HLEN);
        *vid = ntohs(vh->h_vlan_TCI) & VLAN_VID_MASK;
        if (skb_vlan_pop(skb)) { kfree_skb(skb); return NULL; }
        return skb;
    }
native:
    *vid = port->pvid ? port->pvid : 1;
    return skb;
}

struct sk_buff *vswitch_vlan_tag(struct sk_buff *skb,
                                 struct vswitch_port *port, u16 vid)
{
    if (vid == port->pvid)
        return skb;
    if (skb_vlan_push(skb, htons(ETH_P_8021Q), vid)) {
        kfree_skb(skb); return NULL;
    }
    return skb;
}

rx_handler_result_t vswitch_vlan_forward(struct vswitch *sw,
                                         struct vswitch_port *src_port,
                                         struct sk_buff *skb)
{
    struct ethhdr *eth;
    struct vswitch_port *dst_port;
    u16 vid = 0;
    int i, src_idx;

    skb = vswitch_vlan_untag(skb, src_port, &vid);
    if (!skb)
        return RX_HANDLER_CONSUMED;

    src_idx = (int)(src_port - sw->ports);

    if (!vswitch_vlan_port_member(sw, vid, src_idx)) {
        pr_info("vswitch_vlan: port %d not member of VLAN %u, drop\n",
                src_idx, vid);
        kfree_skb(skb);
        return RX_HANDLER_CONSUMED;
    }

    /* skb->data is at L2 (eth header) after untag */
    if (!pskb_may_pull(skb, ETH_HLEN))
        goto drop;

    eth = (struct ethhdr *)skb->data;
    vswitch_fdb_learn(sw, eth->h_source, src_port);

    if (!is_multicast_ether_addr(eth->h_dest)) {
        dst_port = vswitch_fdb_lookup(sw, eth->h_dest);
        if (dst_port && dst_port != src_port) {
            int dst_idx = (int)(dst_port - sw->ports);
            if (vswitch_vlan_port_member(sw, vid, dst_idx)) {
                struct sk_buff *skb2 = skb_clone(skb, GFP_ATOMIC);
                if (skb2) {
                    skb2 = vswitch_vlan_tag(skb2, dst_port, vid);
                    if (skb2)
                        vlan_send(skb2, dst_port);
                }
                kfree_skb(skb);
                return RX_HANDLER_CONSUMED;
            }
        }
    }

    /* Flood within VLAN */
    for (i = 0; i < sw->num_ports; i++) {
        struct vswitch_port *p = &sw->ports[i];
        struct sk_buff *skb2;
        if (i == src_idx || !p->dev) continue;
        if (!vswitch_vlan_port_member(sw, vid, i)) continue;
        skb2 = skb_clone(skb, GFP_ATOMIC);
        if (!skb2) continue;
        skb2 = vswitch_vlan_tag(skb2, p, vid);
        if (!skb2) continue;
        vlan_send(skb2, p);
    }

drop:
    kfree_skb(skb);
    return RX_HANDLER_CONSUMED;
}

EXPORT_SYMBOL_GPL(vswitch_vlan_init);
EXPORT_SYMBOL_GPL(vswitch_vlan_port_add);
EXPORT_SYMBOL_GPL(vswitch_vlan_port_del);
EXPORT_SYMBOL_GPL(vswitch_vlan_port_member);
EXPORT_SYMBOL_GPL(vswitch_vlan_untag);
EXPORT_SYMBOL_GPL(vswitch_vlan_tag);
EXPORT_SYMBOL_GPL(vswitch_vlan_forward);
