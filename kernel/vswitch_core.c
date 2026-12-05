// SPDX-License-Identifier: GPL-2.0
/* vswitch_core.c — module init/exit, bridge net_device, port management */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/netdevice.h>
#include <linux/slab.h>
#include "vswitch.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("vswitch project");
MODULE_DESCRIPTION("Virtual Software Switch with VLAN support");
MODULE_VERSION("1.0");

static struct vswitch *g_sw;

/* Declare the chrdev helpers (defined in vswitch_ioctl.c) */
extern int  vswitch_chrdev_init(struct vswitch *sw);
extern void vswitch_chrdev_exit(void);

int vswitch_port_add(struct vswitch *sw, struct net_device *dev)
{
    struct vswitch_port *port;
    if (sw->num_ports >= VSWITCH_MAX_PORTS) return -ENOSPC;

    port       = &sw->ports[sw->num_ports++];
    port->dev  = dev;
    port->sw   = sw;
    port->pvid = 1;

    return netdev_rx_handler_register(dev, vswitch_handle_frame, port);
}

void vswitch_port_del(struct vswitch *sw, struct net_device *dev)
{
    int i;
    netdev_rx_handler_unregister(dev);
    for (i = 0; i < sw->num_ports; i++) {
        if (sw->ports[i].dev == dev) {
            memmove(&sw->ports[i], &sw->ports[i + 1],
                    (sw->num_ports - i - 1) * sizeof(struct vswitch_port));
            sw->num_ports--;
            return;
        }
    }
}

static int       vswitch_dev_open(struct net_device *d) { return 0; }
static int       vswitch_dev_stop(struct net_device *d) { return 0; }
static netdev_tx_t vswitch_dev_xmit(struct sk_buff *skb,
                                     struct net_device *d)
{ dev_kfree_skb(skb); return NETDEV_TX_OK; }

static const struct net_device_ops vswitch_netdev_ops = {
    .ndo_open       = vswitch_dev_open,
    .ndo_stop       = vswitch_dev_stop,
    .ndo_start_xmit = vswitch_dev_xmit,
};

static void vswitch_setup(struct net_device *dev)
{
    ether_setup(dev);
    dev->netdev_ops  = &vswitch_netdev_ops;
    dev->priv_flags |= IFF_EBRIDGE;
}

static int __init vswitch_init(void)
{
    struct net_device *ndev;
    int err;

    ndev = alloc_netdev(sizeof(struct vswitch), "vswitch0",
                        NET_NAME_UNKNOWN, vswitch_setup);
    if (!ndev) return -ENOMEM;

    g_sw = netdev_priv(ndev);
    memset(g_sw, 0, sizeof(*g_sw));
    g_sw->dev = ndev;
    spin_lock_init(&g_sw->fdb_lock);
    hash_init(g_sw->fdb);
    vswitch_fdb_init_timer(g_sw);
    vswitch_vlan_init(g_sw);

    err = register_netdev(ndev);
    if (err) { free_netdev(ndev); return err; }

    err = vswitch_chrdev_init(g_sw);
    if (err) { unregister_netdev(ndev); free_netdev(ndev); return err; }

    pr_info("vswitch: loaded — bridge=%s, control=/dev/vswitch\n",
            ndev->name);
    return 0;
}

static void __exit vswitch_exit(void)
{
    int i;
    vswitch_chrdev_exit();
    del_timer_sync(&g_sw->ageing_timer);
    for (i = 0; i < g_sw->num_ports; i++)
        if (g_sw->ports[i].dev)
            netdev_rx_handler_unregister(g_sw->ports[i].dev);
    vswitch_fdb_flush(g_sw);
    unregister_netdev(g_sw->dev);
    free_netdev(g_sw->dev);
    pr_info("vswitch: unloaded\n");
}

module_init(vswitch_init);
module_exit(vswitch_exit);

