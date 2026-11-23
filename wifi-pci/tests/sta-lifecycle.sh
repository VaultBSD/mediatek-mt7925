#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Run as root on the isolated FreeBSD VFIO guest with the lab KLDs loaded.
set -eu

cfg=${1:?usage: sta-lifecycle.sh /path/to/wpa_supplicant.conf}
test -s "$cfg"
test "$(sysctl -n net.wlan.devices)" = mt7925_pci0
boot=$(sysctl -n kern.boottime)
pciconf -l | grep '^mt7925_pci0@pci0:1:0:0:'
ctrl=$(mktemp -d /var/run/mt7925-lifecycle.XXXXXX)
wlan=$(ifconfig wlan create wlandev mt7925_pci0)
cli() { wpa_cli -p "$ctrl" -i "$wlan" "$@"; }
wait_state() {
	for _ in $(jot 25); do
		if cli status 2>/dev/null | grep -qx "wpa_state=$1"; then
			return 0
		fi
		sleep 1
	done
	echo "Timed out waiting for WPA state $1" >&2
	return 1
}
ifconfig "$wlan" up
wpa_supplicant -B -s -P "$ctrl/pid" -C "$ctrl" -i "$wlan" -c "$cfg"
test -s "$ctrl/pid"

for cycle in 1 2 3; do
	wait_state COMPLETED
	ifconfig "$wlan" | grep -q 'status: associated'
	printf 'PASS: cycle %s associated; WPA completed\n' "$cycle"
	[ "$cycle" != 3 ] || break
	test "$(cli disconnect)" = OK
	wait_state DISCONNECTED
	test "$(cli reconnect)" = OK
	printf 'PASS: cycle %s disconnected; reconnect requested\n' "$cycle"
done

# Exercise the original failing path: remove the interface after association.
kill -TERM "$(cat "$ctrl/pid")"
timeout 15 ifconfig "$wlan" destroy
if ifconfig "$wlan" >/dev/null 2>&1; then
	echo "$wlan still exists" >&2
	exit 1
fi
echo 'PASS: associated interface destroyed'
timeout 20 devctl detach pci0:1:0:0
pciconf -l | grep '^none[0-9]*@pci0:1:0:0:.*vendor=0x14c3 device=0x0717'
test -z "$(sysctl -n net.wlan.devices)"
test "$(sysctl -n kern.boottime)" = "$boot"
echo 'PASS: checked detach succeeded without a guest reboot'
