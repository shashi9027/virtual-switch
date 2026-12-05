#!/bin/bash
# Remove everything created by setup_demo.sh
# Usage: sudo ./scripts/teardown_demo.sh

if [ "$(id -u)" -ne 0 ]; then
    echo "Please run as root: sudo $0" >&2
    exit 1
fi

ip netns del host1 2>/dev/null
ip netns del host2 2>/dev/null
ip link del veth0 2>/dev/null
ip link del veth2 2>/dev/null
rmmod vswitch 2>/dev/null
echo "Demo torn down."
