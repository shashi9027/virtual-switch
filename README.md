# vswitch — A Virtual Software Switch for Linux

A Linux kernel module that implements a small **Layer 2 Ethernet switch** in software, with **MAC learning**, **MAC ageing** and **IEEE 802.1Q VLAN** support, plus a command-line tool (`vswitchctl`) to manage it from userspace.

It is built for learning and experimentation: the whole thing is about 1,200 lines of C, and you can test it entirely on one machine using `veth` pairs and network namespaces, with no physical NICs needed.

```
   ┌──────────┐                                  ┌──────────┐
   │  host1   │                                  │  host2   │
   │ (netns)  │                                  │ (netns)  │
   │ 10.0.0.1 │                                  │ 10.0.0.2 │
   └────┬─────┘                                  └────┬─────┘
      veth1                                         veth3
        │                                             │
      veth0 ──┐                                 ┌── veth2
              │        ┌───────────────┐        │
              └───────►│    vswitch    │◄───────┘
                 port 0│  (vswitch0)   │port 1
                       │  FDB · VLANs  │
                       └───────────────┘
                          kernel module
                                ▲
                                │ ioctl on /dev/vswitch
                         ┌──────┴──────┐
                         │ vswitchctl  │
                         └─────────────┘
```

## Features

- **Learning switch**: learns source MACs per port and forwards known unicast frames only to the right port.
- **Flooding**: broadcast, multicast and unknown-unicast frames are flooded to all other ports.
- **MAC ageing**: a timer removes forwarding entries that have been idle for 300 s (checked every 30 s).
- **802.1Q VLANs**: per-port VLAN membership, native (untagged) VLAN per port, and tag/untag on ingress and egress.
- **Per-port statistics**: RX/TX packet counters.
- **Control interface**: character device `/dev/vswitch` driven by ioctls, wrapped by the `vswitchctl` CLI.
- **Up to 8 ports** and VLAN IDs up to 4095 (tunable in `vswitch.h`).

## Repository layout

```
virtualswitch/
├── Makefile                 top-level build (module + tool)
├── LICENSE                  GPL-2.0
├── kernel/                  kernel module
│   ├── Makefile
│   ├── vswitch.h
│   ├── vswitch_core.c
│   ├── vswitch_rx.c
│   ├── vswitch_fdb.c
│   ├── vswitch_vlan.c
│   └── vswitch_ioctl.c
├── tools/                   userspace control tool
│   ├── Makefile
│   └── vswitchctl.c
└── scripts/                 demo helpers
    ├── setup_demo.sh
    └── teardown_demo.sh
```

## How it works

| File | Role |
|---|---|
| `kernel/vswitch.h` | Shared structures, tunables and ioctl definitions |
| `kernel/vswitch_core.c` | Module init/exit, creates the `vswitch0` net device, adds and removes ports |
| `kernel/vswitch_rx.c` | Frame receive path (non-VLAN mode): learn, look up, forward or flood |
| `kernel/vswitch_fdb.c` | Forwarding database: hash table (256 buckets) of MAC → port, with ageing timer |
| `kernel/vswitch_vlan.c` | 802.1Q logic: membership bitmaps, tag/untag, VLAN-aware forwarding |
| `kernel/vswitch_ioctl.c` | `/dev/vswitch` character device and ioctl handlers |
| `tools/vswitchctl.c` | Userspace CLI |
| `scripts/setup_demo.sh` | Demo script that builds a two-host test topology |
| `scripts/teardown_demo.sh` | Removes everything the demo created |

**Receive path.** When a NIC is added as a port, the module registers a `netdev_rx_handler` on it. Every frame that arrives on that interface is handed to `vswitch_handle_frame()` before the normal network stack sees it. The handler learns the source MAC, then looks up the destination MAC in the FDB. A known destination gets a cloned `skb` sent out of the destination port with `dev_queue_xmit()`. Otherwise the frame is flooded to all other ports.

**VLAN mode.** When VLAN mode is on, frames go through `vswitch_vlan_forward()` instead:

1. **Ingress.** A tagged frame has its tag popped and its VID recorded. An untagged frame is assigned the port's native VLAN (`pvid`).
2. **Membership check.** If the ingress port is not a member of that VLAN, the frame is dropped.
3. **Forwarding.** Forwarding and flooding are limited to ports that are members of the same VLAN.
4. **Egress.** The frame is sent tagged, unless the VID equals the egress port's native VLAN, in which case it is sent untagged.

## Requirements

- Linux with kernel headers installed for the running kernel (`/lib/modules/$(uname -r)/build` must exist)
- `gcc`, `make`
- Root privileges to load the module
- **Kernel 6.4 or newer.** `vswitch_ioctl.c` uses the single-argument `class_create()`, which was introduced in 6.4. For older kernels, change it to `class_create(THIS_MODULE, VSWITCH_CHRDEV_NAME)`.
- For the demo: `iproute2` and `net-tools` (the demo script uses `ip` and `arp`)

The module has been built and tested on Linux 6.12 (aarch64, Raspberry Pi).

## Build

```bash
git clone https://github.com/shashi9027/virtualswitch.git
cd virtualswitch
make            # builds kernel/vswitch.ko and tools/vswitchctl
```

To install system-wide (module into `/lib/modules/.../extra`, CLI into `/usr/local/sbin`):

```bash
sudo make install
sudo modprobe vswitch
```

Or load it straight from the build directory:

```bash
sudo insmod kernel/vswitch.ko
```

Check that it loaded:

```bash
dmesg | tail
# vswitch: loaded — bridge=vswitch0, control=/dev/vswitch
ip link show vswitch0
```

Unload with `sudo rmmod vswitch`. Clean up build files with `make clean`.

## `vswitchctl` usage

```
vswitchctl port add <ifname>                   add an interface as a switch port
vswitchctl port del <ifname>                   remove an interface from the switch
vswitchctl vlan enable                         turn on 802.1Q mode
vswitchctl vlan disable                        turn off 802.1Q mode
vswitchctl vlan add <port_idx> <vid> [--native]   put a port in a VLAN
vswitchctl vlan del <port_idx> <vid>           remove a port from a VLAN
vswitchctl show                                print ports, PVIDs and counters
```

`<port_idx>` is the index shown in the `IDX` column of `vswitchctl show` (ports are numbered in the order they were added, starting at 0). `--native` makes that VLAN the port's untagged (native) VLAN.

Example output:

```
═══════════════════ vswitch status ════════════════════
  VLAN mode : disabled
  Ports     : 2 / 8

  IDX   INTERFACE     PVID    RX packets      TX packets
  ────  ────────────  ──────  ──────────────  ──────────────
  0     veth0         1       12              12
  1     veth2         1       12              12
═══════════════════════════════════════════════════════
```

## Quick start: two hosts on one machine

To build this topology automatically, run `sudo ./scripts/setup_demo.sh` (after `make`). The manual steps are:

```bash
# 1. Load the module and bring up the bridge device
sudo insmod kernel/vswitch.ko
sudo ip link set vswitch0 up

# 2. Create two veth pairs and two network namespaces
sudo ip link add veth0 type veth peer name veth1
sudo ip link add veth2 type veth peer name veth3
sudo ip netns add host1
sudo ip netns add host2
sudo ip link set veth1 netns host1
sudo ip link set veth3 netns host2

# 3. Bring up the switch-side ends and attach them as ports
sudo ip link set veth0 up promisc on
sudo ip link set veth2 up promisc on
sudo ./tools/vswitchctl port add veth0
sudo ./tools/vswitchctl port add veth2

# 4. Configure the host-side ends
sudo ip netns exec host1 ip link set veth1 up
sudo ip netns exec host2 ip link set veth3 up
sudo ip netns exec host1 ip addr add 10.0.0.1/24 dev veth1
sudo ip netns exec host2 ip addr add 10.0.0.2/24 dev veth3

# 5. Test
sudo ip netns exec host1 ping -c 3 10.0.0.2
sudo ./tools/vswitchctl show
```

The demo script also adds static ARP entries on both hosts and turns off `rp_filter`. This keeps the test deterministic while you are developing, and stops the kernel from dropping forwarded frames.

### Cleanup

Run `sudo ./scripts/teardown_demo.sh`, or by hand:

```bash
sudo ip netns del host1
sudo ip netns del host2
sudo ip link del veth0
sudo ip link del veth2
sudo rmmod vswitch
```

## VLAN example

Put two hosts on VLAN 10 and isolate a third on VLAN 20:

```bash
sudo ./tools/vswitchctl vlan enable

sudo ./tools/vswitchctl vlan add 0 10 --native     # port 0: untagged VLAN 10
sudo ./tools/vswitchctl vlan add 1 10 --native     # port 1: untagged VLAN 10
sudo ./tools/vswitchctl vlan add 2 20 --native     # port 2: untagged VLAN 20

sudo ./tools/vswitchctl show
```

Ports 0 and 1 can now talk to each other; port 2 is isolated from them. To carry a VLAN as **tagged** traffic (a trunk-style port), add it without `--native`:

```bash
sudo ./tools/vswitchctl vlan add 1 20              # port 1 also carries VLAN 20, tagged
```

> **Important:** once VLAN mode is on, a port only forwards traffic for VLANs it has been added to. Each port starts with native VLAN 1, but it is **not** automatically a member of VLAN 1. Run `vswitchctl vlan add <port> 1` for each port that should still carry default-VLAN traffic, or you will see `not member of VLAN 1, drop` in `dmesg`.

## Configuration

Tunables live at the top of `vswitch.h`:

| Macro | Default | Meaning |
|---|---|---|
| `VSWITCH_MAX_PORTS` | 8 | Maximum number of ports |
| `VSWITCH_FDB_BITS` | 8 | FDB hash table size (2^8 = 256 buckets) |
| `VSWITCH_FDB_AGEING` | 300 | MAC ageing timeout, in seconds |
| `VSWITCH_MAX_VLANS` | 4096 | VLAN ID space |

If you change `VSWITCH_MAX_PORTS`, change it in `vswitchctl.c` too. The ioctl structures are duplicated there and **must stay in sync** with `vswitch.h`.

## Debugging

```bash
dmesg -w                         # module log messages
sudo ip netns exec host1 tcpdump -i veth1 -e     # see frames (and VLAN tags) on a host
cat /proc/net/dev                # interface counters
```

## Known limitations

This is a learning project, not a production switch. Things to be aware of:

- No locking around the port table or VLAN state, so changing ports or VLANs while traffic is flowing is not safe.
- `port del` does not purge the removed port's FDB entries, and it shifts the port array, which can leave stale pointers behind. Remove ports only when the switch is idle, or reload the module.
- The FDB is shared by all VLANs (it is not keyed by VLAN ID).
- No Spanning Tree Protocol, so loops in your topology will cause broadcast storms.
- No IGMP/MLD snooping; multicast is flooded like broadcast.
- Only the initial network namespace is supported, and there is a single global switch instance (`vswitch0`).
- Packet counters are plain integers, not per-CPU or atomic.

## Possible next steps

- Per-VLAN FDB and static FDB entries
- Spanning Tree (STP/RSTP)
- Netlink interface (replace ioctls)
- `/proc` or `debugfs` view of the FDB
- RCU-based port list and proper locking
- Trunk/access port modes and VLAN filtering on egress

## License

GPL-2.0, as declared in the source files (`SPDX-License-Identifier: GPL-2.0`). See [LICENSE](LICENSE). Kernel modules that use GPL-only symbols must be GPL-licensed.
