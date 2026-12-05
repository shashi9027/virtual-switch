/* SPDX-License-Identifier: GPL-2.0 */
#ifndef VSWITCH_H
#define VSWITCH_H

#include <linux/netdevice.h>
#include <linux/if_ether.h>
#include <linux/if_vlan.h>
#include <linux/spinlock.h>
#include <linux/hashtable.h>
#include <linux/timer.h>
#include <linux/bitmap.h>

/* ------------------------------------------------------------------ */
/*  Tunables                                                           */
/* ------------------------------------------------------------------ */
#define VSWITCH_MAX_PORTS     8
#define VSWITCH_FDB_BITS      8          /* 256-bucket hash table      */
#define VSWITCH_FDB_AGEING    300        /* MAC ageing timeout (s)     */
#define VSWITCH_MAX_VLANS     4096       /* 802.1Q: 0–4095             */

/* ------------------------------------------------------------------ */
/*  Per-port state                                                     */
/* ------------------------------------------------------------------ */
struct vswitch_port {
    struct net_device   *dev;            /* the enslaved NIC           */
    struct vswitch      *sw;             /* back-pointer               */
    u16                  pvid;           /* native / untagged VLAN     */
    unsigned long        rx_packets;
    unsigned long        tx_packets;
};

/* ------------------------------------------------------------------ */
/*  Forwarding Database (MAC → port)                                  */
/* ------------------------------------------------------------------ */
struct fdb_entry {
    u8                   mac[ETH_ALEN];
    struct vswitch_port *port;
    unsigned long        updated;        /* jiffies timestamp          */
    struct hlist_node    hnode;
};

/* ------------------------------------------------------------------ */
/*  The switch                                                         */
/* ------------------------------------------------------------------ */
struct vswitch {
    struct net_device   *dev;                        /* bridge netdev  */

    /* ports */
    struct vswitch_port  ports[VSWITCH_MAX_PORTS];
    int                  num_ports;

    /* forwarding database */
    DECLARE_HASHTABLE(fdb, VSWITCH_FDB_BITS);
    spinlock_t           fdb_lock;
    struct timer_list    ageing_timer;

    /* VLAN subsystem */
    bool                 vlan_enabled;
    /*
     * vlan_members[vid] is a bitmask of port indices that belong
     * to VLAN <vid>.  One unsigned long covers up to 64 ports;
     * enough for VSWITCH_MAX_PORTS = 8.
     */
    unsigned long        vlan_members[VSWITCH_MAX_VLANS];
};

/* ------------------------------------------------------------------ */
/*  Netlink / ioctl command IDs shared with userspace                 */
/* ------------------------------------------------------------------ */
#define VSWITCH_IOCTL_MAGIC     'V'
#define VSWITCH_IOC_PORT_ADD    _IOW(VSWITCH_IOCTL_MAGIC, 1, char[IFNAMSIZ])
#define VSWITCH_IOC_PORT_DEL    _IOW(VSWITCH_IOCTL_MAGIC, 2, char[IFNAMSIZ])
#define VSWITCH_IOC_VLAN_ADD    _IOW(VSWITCH_IOCTL_MAGIC, 3, struct vswitch_vlan_cmd)
#define VSWITCH_IOC_VLAN_DEL    _IOW(VSWITCH_IOCTL_MAGIC, 4, struct vswitch_vlan_cmd)
#define VSWITCH_IOC_VLAN_EN     _IO (VSWITCH_IOCTL_MAGIC, 5)
#define VSWITCH_IOC_VLAN_DIS    _IO (VSWITCH_IOCTL_MAGIC, 6)
#define VSWITCH_IOC_SHOW        _IOR(VSWITCH_IOCTL_MAGIC, 7, struct vswitch_info)

/* Payload for VLAN add/del ioctls */
struct vswitch_vlan_cmd {
    int  port_idx;
    u16  vid;
    bool untagged;          /* true = native VLAN for this port */
};

/* Payload for VSWITCH_IOC_SHOW */
struct vswitch_port_info {
    char  ifname[IFNAMSIZ];
    u16   pvid;
    u64   rx_packets;
    u64   tx_packets;
};

struct vswitch_info {
    int                    num_ports;
    bool                   vlan_enabled;
    struct vswitch_port_info ports[VSWITCH_MAX_PORTS];
};

/* ------------------------------------------------------------------ */
/*  Function prototypes                                                */
/* ------------------------------------------------------------------ */

/* core */
int  vswitch_port_add(struct vswitch *sw, struct net_device *dev);
void vswitch_port_del(struct vswitch *sw, struct net_device *dev);

/* FDB */
void                 vswitch_fdb_learn(struct vswitch *sw, const u8 *mac,
                                        struct vswitch_port *port);
struct vswitch_port *vswitch_fdb_lookup(struct vswitch *sw, const u8 *mac);
void                 vswitch_fdb_flush(struct vswitch *sw);
void                 vswitch_fdb_init_timer(struct vswitch *sw);

/* RX handler */
rx_handler_result_t  vswitch_handle_frame(struct sk_buff **pskb);

/* VLAN */
void vswitch_vlan_init(struct vswitch *sw);
int  vswitch_vlan_port_add(struct vswitch *sw, u16 vid,
                            int port_idx, bool untagged);
int  vswitch_vlan_port_del(struct vswitch *sw, u16 vid, int port_idx);
bool vswitch_vlan_port_member(struct vswitch *sw, u16 vid, int port_idx);
struct sk_buff *vswitch_vlan_untag(struct sk_buff *skb,
                                    struct vswitch_port *port, u16 *vid);
struct sk_buff *vswitch_vlan_tag(struct sk_buff *skb,
                                  struct vswitch_port *port, u16 vid);
rx_handler_result_t vswitch_vlan_forward(struct vswitch *sw,
                                          struct vswitch_port *src_port,
                                          struct sk_buff *skb);

#endif /* VSWITCH_H */


int  vswitch_chrdev_init(struct vswitch *sw);
void vswitch_chrdev_exit(void);
