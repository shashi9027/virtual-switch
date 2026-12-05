// SPDX-License-Identifier: GPL-2.0
/*
 * vswitch_ioctl.c — character device + ioctl interface
 *
 * Registers /dev/vswitch so that the vswitchctl userspace tool can
 * send commands to the switch via ioctl().
 *
 * Each ioctl maps directly to a vswitch_* function defined in the
 * other modules.  copy_from_user / copy_to_user are used for all
 * data movement to/from userspace.
 *
 * Designed to be called from vswitch_core.c:
 *   vswitch_chrdev_init(sw)   — call in module_init
 *   vswitch_chrdev_exit()     — call in module_exit
 */

#include <linux/module.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/netdevice.h>
#include "vswitch.h"

#define VSWITCH_CHRDEV_NAME   "vswitch"

static struct vswitch  *g_sw_ref;     /* set by vswitch_chrdev_init */
static dev_t            g_devno;
static struct cdev      g_cdev;
static struct class    *g_class;
static struct device   *g_device;

/* ------------------------------------------------------------------ */
/*  ioctl dispatch                                                     */
/* ------------------------------------------------------------------ */

static long vswitch_ioctl(struct file *filp, unsigned int cmd,
                           unsigned long arg)
{
    struct vswitch *sw = g_sw_ref;
    int ret = 0;

    if (!sw)
        return -ENODEV;

    switch (cmd) {

    /* ---- port add ---- */
    case VSWITCH_IOC_PORT_ADD: {
        char ifname[IFNAMSIZ] = {0};
        struct net_device *dev;

        if (copy_from_user(ifname, (void __user *)arg, IFNAMSIZ - 1))
            return -EFAULT;

        dev = dev_get_by_name(&init_net, ifname);
        if (!dev) return -ENODEV;

        ret = vswitch_port_add(sw, dev);
        dev_put(dev);
        break;
    }

    /* ---- port del ---- */
    case VSWITCH_IOC_PORT_DEL: {
        char ifname[IFNAMSIZ] = {0};
        struct net_device *dev;

        if (copy_from_user(ifname, (void __user *)arg, IFNAMSIZ - 1))
            return -EFAULT;

        dev = dev_get_by_name(&init_net, ifname);
        if (!dev) return -ENODEV;

        vswitch_port_del(sw, dev);
        dev_put(dev);
        break;
    }

    /* ---- vlan add ---- */
    case VSWITCH_IOC_VLAN_ADD: {
        struct vswitch_vlan_cmd vc;

        if (copy_from_user(&vc, (void __user *)arg, sizeof(vc)))
            return -EFAULT;

        ret = vswitch_vlan_port_add(sw, vc.vid, vc.port_idx, vc.untagged);
        break;
    }

    /* ---- vlan del ---- */
    case VSWITCH_IOC_VLAN_DEL: {
        struct vswitch_vlan_cmd vc;

        if (copy_from_user(&vc, (void __user *)arg, sizeof(vc)))
            return -EFAULT;

        ret = vswitch_vlan_port_del(sw, vc.vid, vc.port_idx);
        break;
    }

    /* ---- vlan enable / disable ---- */
    case VSWITCH_IOC_VLAN_EN:
        sw->vlan_enabled = true;
        pr_info("vswitch: VLAN mode ON\n");
        break;

    case VSWITCH_IOC_VLAN_DIS:
        sw->vlan_enabled = false;
        pr_info("vswitch: VLAN mode OFF\n");
        break;

    /* ---- show ---- */
    case VSWITCH_IOC_SHOW: {
        struct vswitch_info info;
        int i;

        memset(&info, 0, sizeof(info));
        info.num_ports    = sw->num_ports;
        info.vlan_enabled = sw->vlan_enabled;

        for (i = 0; i < sw->num_ports; i++) {
            struct vswitch_port     *p  = &sw->ports[i];
            struct vswitch_port_info *pi = &info.ports[i];

            if (p->dev)
                strscpy(pi->ifname, p->dev->name, IFNAMSIZ);
            pi->pvid       = p->pvid;
            pi->rx_packets = p->rx_packets;
            pi->tx_packets = p->tx_packets;
        }

        if (copy_to_user((void __user *)arg, &info, sizeof(info)))
            return -EFAULT;
        break;
    }

    default:
        return -ENOTTY;
    }

    return ret;
}

static int vswitch_chrdev_open(struct inode *inode, struct file *filp)
{
    return 0;   /* nothing to do; stateless */
}

static int vswitch_chrdev_release(struct inode *inode, struct file *filp)
{
    return 0;
}

static const struct file_operations vswitch_fops = {
    .owner          = THIS_MODULE,
    .open           = vswitch_chrdev_open,
    .release        = vswitch_chrdev_release,
    .unlocked_ioctl = vswitch_ioctl,
};

/* ------------------------------------------------------------------ */
/*  Init / exit (called from vswitch_core.c)                          */
/* ------------------------------------------------------------------ */

int vswitch_chrdev_init(struct vswitch *sw)
{
    int ret;

    g_sw_ref = sw;

    ret = alloc_chrdev_region(&g_devno, 0, 1, VSWITCH_CHRDEV_NAME);
    if (ret < 0) {
        pr_err("vswitch: alloc_chrdev_region failed: %d\n", ret);
        return ret;
    }

    cdev_init(&g_cdev, &vswitch_fops);
    g_cdev.owner = THIS_MODULE;

    ret = cdev_add(&g_cdev, g_devno, 1);
    if (ret < 0) {
        pr_err("vswitch: cdev_add failed: %d\n", ret);
        goto err_region;
    }

    g_class = class_create(VSWITCH_CHRDEV_NAME);
    if (IS_ERR(g_class)) {
        ret = PTR_ERR(g_class);
        pr_err("vswitch: class_create failed: %d\n", ret);
        goto err_cdev;
    }

    g_device = device_create(g_class, NULL, g_devno, NULL,
                              VSWITCH_CHRDEV_NAME);
    if (IS_ERR(g_device)) {
        ret = PTR_ERR(g_device);
        pr_err("vswitch: device_create failed: %d\n", ret);
        goto err_class;
    }

    pr_info("vswitch: control device /dev/%s created (major=%d)\n",
            VSWITCH_CHRDEV_NAME, MAJOR(g_devno));
    return 0;

err_class:
    class_destroy(g_class);
err_cdev:
    cdev_del(&g_cdev);
err_region:
    unregister_chrdev_region(g_devno, 1);
    return ret;
}

void vswitch_chrdev_exit(void)
{
    device_destroy(g_class, g_devno);
    class_destroy(g_class);
    cdev_del(&g_cdev);
    unregister_chrdev_region(g_devno, 1);
    pr_info("vswitch: control device removed\n");
}

