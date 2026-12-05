// SPDX-License-Identifier: GPL-2.0
/*
 * vswitchctl.c — userspace control utility for the vswitch kernel module
 *
 * Usage:
 *   vswitchctl port add <ifname>
 *   vswitchctl port del <ifname>
 *   vswitchctl vlan enable
 *   vswitchctl vlan disable
 *   vswitchctl vlan add  <port_idx> <vid> [--native]
 *   vswitchctl vlan del  <port_idx> <vid>
 *   vswitchctl show
 *
 * Communication with the kernel module is done via ioctl on the
 * /dev/vswitch character device (or a fallback proc file).
 *
 * Build:
 *   gcc -O2 -Wall -o vswitchctl vswitchctl.c
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <net/if.h>           /* IFNAMSIZ */
#include <linux/types.h>

/* ------------------------------------------------------------------ */
/*  Mirror the kernel-side ioctl definitions (keep in sync!)          */
/* ------------------------------------------------------------------ */
#define VSWITCH_MAX_PORTS   8

#define VSWITCH_IOCTL_MAGIC  'V'
#define VSWITCH_IOC_PORT_ADD  _IOW(VSWITCH_IOCTL_MAGIC, 1, char[IFNAMSIZ])
#define VSWITCH_IOC_PORT_DEL  _IOW(VSWITCH_IOCTL_MAGIC, 2, char[IFNAMSIZ])
#define VSWITCH_IOC_VLAN_ADD  _IOW(VSWITCH_IOCTL_MAGIC, 3, struct vswitch_vlan_cmd)
#define VSWITCH_IOC_VLAN_DEL  _IOW(VSWITCH_IOCTL_MAGIC, 4, struct vswitch_vlan_cmd)
#define VSWITCH_IOC_VLAN_EN   _IO (VSWITCH_IOCTL_MAGIC, 5)
#define VSWITCH_IOC_VLAN_DIS  _IO (VSWITCH_IOCTL_MAGIC, 6)
#define VSWITCH_IOC_SHOW      _IOR(VSWITCH_IOCTL_MAGIC, 7, struct vswitch_info)

struct vswitch_vlan_cmd {
    int      port_idx;
    uint16_t vid;
    bool     untagged;
};

struct vswitch_port_info {
    char     ifname[IFNAMSIZ];
    uint16_t pvid;
    uint64_t rx_packets;
    uint64_t tx_packets;
};

struct vswitch_info {
    int                    num_ports;
    bool                   vlan_enabled;
    struct vswitch_port_info ports[VSWITCH_MAX_PORTS];
};

/* ------------------------------------------------------------------ */
/*  Helpers                                                            */
/* ------------------------------------------------------------------ */
#define RED     "\033[31m"
#define GREEN   "\033[32m"
#define YELLOW  "\033[33m"
#define CYAN    "\033[36m"
#define BOLD    "\033[1m"
#define RESET   "\033[0m"

static void die(const char *msg)
{
    fprintf(stderr, RED "error: " RESET "%s: %s\n", msg, strerror(errno));
    exit(EXIT_FAILURE);
}

static int open_device(void)
{
    int fd = open("/dev/vswitch", O_RDWR);
    if (fd < 0)
        die("cannot open /dev/vswitch — is the vswitch module loaded?");
    return fd;
}

/* ------------------------------------------------------------------ */
/*  Command handlers                                                   */
/* ------------------------------------------------------------------ */

static void cmd_port_add(int argc, char **argv)
{
    /* vswitchctl port add <ifname> */
    if (argc < 4) {
        fprintf(stderr, "usage: vswitchctl port add <ifname>\n");
        exit(EXIT_FAILURE);
    }
    char ifname[IFNAMSIZ] = {0};
    strncpy(ifname, argv[3], IFNAMSIZ - 1);

    int fd = open_device();
    if (ioctl(fd, VSWITCH_IOC_PORT_ADD, ifname) < 0)
        die("port add failed");
    close(fd);

    printf(GREEN "✓" RESET " Port " BOLD "%s" RESET " added to vswitch\n",
           ifname);
}

static void cmd_port_del(int argc, char **argv)
{
    /* vswitchctl port del <ifname> */
    if (argc < 4) {
        fprintf(stderr, "usage: vswitchctl port del <ifname>\n");
        exit(EXIT_FAILURE);
    }
    char ifname[IFNAMSIZ] = {0};
    strncpy(ifname, argv[3], IFNAMSIZ - 1);

    int fd = open_device();
    if (ioctl(fd, VSWITCH_IOC_PORT_DEL, ifname) < 0)
        die("port del failed");
    close(fd);

    printf(YELLOW "✓" RESET " Port " BOLD "%s" RESET " removed from vswitch\n",
           ifname);
}

static void cmd_vlan_enable(void)
{
    int fd = open_device();
    if (ioctl(fd, VSWITCH_IOC_VLAN_EN) < 0)
        die("vlan enable failed");
    close(fd);
    printf(GREEN "✓" RESET " VLAN mode " BOLD "enabled" RESET "\n");
}

static void cmd_vlan_disable(void)
{
    int fd = open_device();
    if (ioctl(fd, VSWITCH_IOC_VLAN_DIS) < 0)
        die("vlan disable failed");
    close(fd);
    printf(YELLOW "✓" RESET " VLAN mode " BOLD "disabled" RESET "\n");
}

static void cmd_vlan_add(int argc, char **argv)
{
    /*  vswitchctl vlan add <port_idx> <vid> [--native]  */
    if (argc < 5) {
        fprintf(stderr,
                "usage: vswitchctl vlan add <port_idx> <vid> [--native]\n");
        exit(EXIT_FAILURE);
    }

    struct vswitch_vlan_cmd cmd = {
        .port_idx = atoi(argv[3]),
        .vid      = (uint16_t)atoi(argv[4]),
        .untagged = (argc >= 6 && strcmp(argv[5], "--native") == 0),
    };

    if (cmd.vid == 0 || cmd.vid >= 4096) {
        fprintf(stderr, "error: VID must be 1–4094\n");
        exit(EXIT_FAILURE);
    }

    int fd = open_device();
    if (ioctl(fd, VSWITCH_IOC_VLAN_ADD, &cmd) < 0)
        die("vlan add failed");
    close(fd);

    printf(GREEN "✓" RESET " Port %d joined VLAN " BOLD "%u" RESET "%s\n",
           cmd.port_idx, cmd.vid,
           cmd.untagged ? "  (native/untagged)" : "");
}

static void cmd_vlan_del(int argc, char **argv)
{
    /*  vswitchctl vlan del <port_idx> <vid>  */
    if (argc < 5) {
        fprintf(stderr, "usage: vswitchctl vlan del <port_idx> <vid>\n");
        exit(EXIT_FAILURE);
    }

    struct vswitch_vlan_cmd cmd = {
        .port_idx = atoi(argv[3]),
        .vid      = (uint16_t)atoi(argv[4]),
        .untagged = false,
    };

    int fd = open_device();
    if (ioctl(fd, VSWITCH_IOC_VLAN_DEL, &cmd) < 0)
        die("vlan del failed");
    close(fd);

    printf(YELLOW "✓" RESET " Port %d left VLAN " BOLD "%u" RESET "\n",
           cmd.port_idx, cmd.vid);
}

static void cmd_show(void)
{
    struct vswitch_info info = {0};

    int fd = open_device();
    if (ioctl(fd, VSWITCH_IOC_SHOW, &info) < 0)
        die("show failed");
    close(fd);

    printf("\n" BOLD CYAN "═══════════════════ vswitch status ════════════════════" RESET "\n");
    printf("  VLAN mode : %s\n",
           info.vlan_enabled
               ? GREEN "enabled" RESET
               : YELLOW "disabled" RESET);
    printf("  Ports     : %d / %d\n\n", info.num_ports, VSWITCH_MAX_PORTS);

    if (info.num_ports == 0) {
        printf("  (no ports enslaved)\n\n");
        return;
    }

    printf("  %-4s  %-12s  %-6s  %-14s  %-14s\n",
           "IDX", "INTERFACE", "PVID", "RX packets", "TX packets");
    printf("  %-4s  %-12s  %-6s  %-14s  %-14s\n",
           "────", "────────────", "──────", "──────────────",
           "──────────────");

    for (int i = 0; i < info.num_ports; i++) {
        struct vswitch_port_info *p = &info.ports[i];
        printf("  %-4d  %-12s  %-6u  %-14llu  %-14llu\n",
               i,
               p->ifname[0] ? p->ifname : "(unknown)",
               p->pvid,
               (unsigned long long)p->rx_packets,
               (unsigned long long)p->tx_packets);
    }
    printf("\n" BOLD CYAN "═══════════════════════════════════════════════════════" RESET "\n\n");
}

/* ------------------------------------------------------------------ */
/*  Help                                                               */
/* ------------------------------------------------------------------ */

static void usage(void)
{
    printf(
        "\n" BOLD "vswitchctl" RESET " — control the vswitch kernel module\n\n"
        BOLD "Port commands:\n" RESET
        "  vswitchctl port add <ifname>               enslave an interface\n"
        "  vswitchctl port del <ifname>               release an interface\n\n"
        BOLD "VLAN commands:\n" RESET
        "  vswitchctl vlan enable                     turn on 802.1Q support\n"
        "  vswitchctl vlan disable                    turn off 802.1Q support\n"
        "  vswitchctl vlan add <port> <vid> [--native]  add port to VLAN\n"
        "  vswitchctl vlan del <port> <vid>           remove port from VLAN\n\n"
        BOLD "Info:\n" RESET
        "  vswitchctl show                            print switch state\n\n"
        BOLD "Examples:\n" RESET
        "  vswitchctl port add eth1\n"
        "  vswitchctl port add eth2\n"
        "  vswitchctl vlan enable\n"
        "  vswitchctl vlan add 0 10 --native          eth1 native VLAN = 10\n"
        "  vswitchctl vlan add 1 10                   eth2 tagged VLAN 10\n"
        "  vswitchctl vlan add 1 20 --native          eth2 native VLAN = 20\n"
        "  vswitchctl show\n\n"
    );
}

/* ------------------------------------------------------------------ */
/*  Entry point                                                        */
/* ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
    if (argc < 2) { usage(); return EXIT_FAILURE; }

    if (strcmp(argv[1], "port") == 0 && argc >= 3) {
        if      (strcmp(argv[2], "add") == 0) cmd_port_add(argc, argv);
        else if (strcmp(argv[2], "del") == 0) cmd_port_del(argc, argv);
        else { fprintf(stderr, "unknown port sub-command: %s\n", argv[2]); return EXIT_FAILURE; }

    } else if (strcmp(argv[1], "vlan") == 0 && argc >= 3) {
        if      (strcmp(argv[2], "enable")  == 0) cmd_vlan_enable();
        else if (strcmp(argv[2], "disable") == 0) cmd_vlan_disable();
        else if (strcmp(argv[2], "add")     == 0) cmd_vlan_add(argc, argv);
        else if (strcmp(argv[2], "del")     == 0) cmd_vlan_del(argc, argv);
        else { fprintf(stderr, "unknown vlan sub-command: %s\n", argv[2]); return EXIT_FAILURE; }

    } else if (strcmp(argv[1], "show") == 0) {
        cmd_show();

    } else {
        usage();
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}

