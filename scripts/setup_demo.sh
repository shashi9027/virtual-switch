#!/bin/bash
# Build a two-host demo topology:
#
#   host1 (10.0.0.1) -- veth1 <-> veth0 --[ vswitch ]-- veth2 <-> veth3 -- host2 (10.0.0.2)
#
# Usage: sudo ./scripts/setup_demo.sh
set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
KO="$ROOT/kernel/vswitch.ko"
CTL="$ROOT/tools/vswitchctl"

if [ "$(id -u)" -ne 0 ]; then
    echo "Please run as root: sudo $0" >&2
    exit 1
fi
if [ ! -f "$KO" ] || [ ! -x "$CTL" ]; then
    echo "Build first: run 'make' in $ROOT" >&2
    exit 1
fi

# Module and bridge device
lsmod | grep -q '^vswitch ' || insmod "$KO"
ip link set vswitch0 up

# veth pairs and namespaces
ip link add veth0 type veth peer name veth1 2>/dev/null || true
ip link add veth2 type veth peer name veth3 2>/dev/null || true
ip netns add host1 2>/dev/null || true
ip netns add host2 2>/dev/null || true
ip link set veth1 netns host1 2>/dev/null || true
ip link set veth3 netns host2 2>/dev/null || true

# Switch-side ends become ports
ip link set veth0 up promisc on
ip link set veth2 up promisc on
"$CTL" port add veth0 2>/dev/null || true
"$CTL" port add veth2 2>/dev/null || true

# Host-side ends
ip netns exec host1 ip link set lo up
ip netns exec host2 ip link set lo up
ip netns exec host1 ip link set veth1 up promisc on
ip netns exec host2 ip link set veth3 up promisc on
ip netns exec host1 ip addr add 10.0.0.1/24 dev veth1 2>/dev/null || true
ip netns exec host2 ip addr add 10.0.0.2/24 dev veth3 2>/dev/null || true

# Static ARP so the demo is deterministic
VETH3_MAC=$(ip netns exec host2 ip link show veth3 | awk '/ether/{print $2}')
VETH1_MAC=$(ip netns exec host1 ip link show veth1 | awk '/ether/{print $2}')
ip netns exec host1 ip neigh replace 10.0.0.2 lladdr "$VETH3_MAC" dev veth1 nud permanent
ip netns exec host2 ip neigh replace 10.0.0.1 lladdr "$VETH1_MAC" dev veth3 nud permanent

# Disable reverse-path filtering so forwarded frames aren't dropped
ip netns exec host1 sysctl -qw net.ipv4.conf.all.rp_filter=0
ip netns exec host2 sysctl -qw net.ipv4.conf.all.rp_filter=0
sysctl -qw net.ipv4.conf.veth0.rp_filter=0
sysctl -qw net.ipv4.conf.veth2.rp_filter=0

echo "Setup complete. Try:  sudo ip netns exec host1 ping -c 3 10.0.0.2"
"$CTL" show
