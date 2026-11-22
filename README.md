# MediaTek MT7925 Bluetooth on FreeBSD 15.1

USB **0e8d:0717** is the Bluetooth function of an MT7925/RZ717 combo card.
The card's PCIe Wi-Fi function requires a separate driver; see the
[MT7925 PCIe port status](wifi-pci/README.md).

This experimental `ng_ubt_mtk.ko` driver initializes the Bluetooth firmware
and inherits FreeBSD's `ng_ubt` USB HCI transport. The protocol engine validates
the complete section map before downloading, transfers firmware in 250-byte
blocks, handles busy/already-loaded sections, bypasses MT7925 sleep protection
and enables the Bluetooth function. Every USB request and retry loop is bounded.

The physical device initialized its firmware on 15.1-RELEASE-p7 in
`freebsd-test` under KASAN. It discovered the Mercusys peer and exchanged
Bluetooth Classic L2CAP packets in both directions. All 600 exchanges
completed successfully. The tracked USB, firmware, Netgraph and mbuf
allocations returned to their baseline counts after the exchange. Warm reset
recovery, suspend and resume, pairing and audio still need validation.
The 1 MiB native L2CAP stream test measured 0.574 Mb/s transmitting from
MediaTek and 0.565 Mb/s receiving from Mercusys in QEMU.

## Build

Run inside FreeBSD. Install kernel sources matching your running kernel; on
PkgBase installations:

```sh
sudo pkg install -r FreeBSD-base FreeBSD-src-sys
freebsd-version -kru
pkg query '%n %v' FreeBSD-kernel-generic FreeBSD-src-sys
```

The running FreeBSD 15.1 kernel and the `FreeBSD-src-sys` package must match,
including the patch level. Reboot after kernel upgrades. For a traditional
installation, extract the matching 15.1 source distribution so
`/usr/src/sys/conf/kern.opts.mk` exists.

In this repository:

```sh
make -j4 SYSDIR=/usr/src/sys
make -C firmware SYSDIR=/usr/src/sys
```

Outputs: `ng_ubt_mtk.ko` and `firmware/mt7925_bt_fw.ko`. Rebuild for each
kernel update. When building for KASAN or KMSAN, pass the matching
`KERNBUILDDIR=/usr/obj/usr/src/amd64.amd64/sys/YOUR_KERNEL` to both commands.
Use the absolute path to the matching FreeBSD 15.1 `sys` tree for `SYSDIR`
if your sources are installed elsewhere.

## Install and try the device

```sh
sudo install -d /boot/modules
sudo install -m 0555 ng_ubt_mtk.ko firmware/mt7925_bt_fw.ko /boot/modules/
sudo kldxref /boot/modules
sudo kldload ng_ubt
sudo kldload /boot/modules/mt7925_bt_fw.ko
sudo kldload /boot/modules/ng_ubt_mtk.ko
```

Load these modules **before** attaching the USB device. The generic `ng_ubt`
driver can otherwise claim it before firmware initialization. In QEMU, load
the modules first, then attach the physical adapter using `usb-host`.
For an already present device, identify its `ugenN.M` address using `usbconfig`
and reset only that address after the modules are loaded:

```sh
usbconfig
sudo usbconfig -d ugen0.4 reset
dmesg | tail -40
```

Replace `ugen0.4` with the actual MediaTek address. A USB reset disconnects
that adapter. Successful initialization prints `MT7925 firmware initialized`
and creates an `ubtN` device. Initialization errors stop attachment; do not
treat a module appearing in `kldstat` as proof the controller works.

For `ubt0`:

```sh
sudo service bluetooth start ubt0
sudo hccontrol -n ubt0hci read_local_version_information
sudo hccontrol -n ubt0hci read_bd_addr
sudo hccontrol -n ubt0hci inquiry
```

Use the actual device number. Verify discovery of a known peer and a real
connection before relying on the driver. OS Bluetooth profiles and BLE support
are controlled by FreeBSD's stack. Firmware initialization alone does not
provide them. See the [FreeBSD Bluetooth handbook](https://docs.freebsd.org/en/books/handbook/advanced-networking/#network-bluetooth).

After successful cold-boot tests, early loading can be configured in
`/boot/loader.conf`:

```text
ng_ubt_load="YES"
mt7925_bt_fw_load="YES"
ng_ubt_mtk_load="YES"
```

Keep console access available when testing boot-time loading. To undo it,
remove these three entries and reboot. Stock kernel modules remain intact.

## Tests

On Linux with Clang, LLVM coverage tools and Python 3:

```sh
CC=clang sh tests/check.sh
```

The same engine is compiled into the kernel module and host tests. Tests
exercise framing, all USB transfer failures and short transfers, malformed
events, invalid firmware, retry limits and the bundled real firmware image.
Recorded coverage is 100% of engine lines and 98.28% of branches. ASan, UBSan
and LeakSanitizer pass on Linux. FreeBSD's userspace runtime lacks LSan.

On FreeBSD 15.1 with matching kernel sources, also run:

```sh
sh tests/check-adapter.sh
```

This tests the actual `ng_ubt_mtk.c` adapter with mocked kernel services.
It exercises probe filters, USB completion and error handling, attachment
cleanup, and shutdown under ASan and UBSan. Coverage is 100% of adapter
lines and branches. Together the two unit suites cover all of the MediaTek
driver's C lines; inherited FreeBSD USB Bluetooth code and firmware binary
data are not part of that measurement.

The engine allocates no memory. Its benchmark uses simulated USB and measures
only CPU cost; it does not measure physical USB download speed or Bluetooth
throughput. Run the firmware-validation fuzzer with:

```sh
clang -g -O1 -I. -fsanitize=fuzzer,address,undefined \
    mt7925.c tests/fuzz_mt7925.c -o .test/fuzz_mt7925
mkdir -p .test/corpus
cp firmware/BT_RAM_CODE_MT7925_1_1_hdr.bin .test/corpus/
ASAN_OPTIONS=quarantine_size_mb=16:detect_leaks=1 \
    .test/fuzz_mt7925 -max_total_time=30 -max_len=4096 \
    -rss_limit_mb=1024 -artifact_prefix=.test/ .test/corpus
```

## Sources and firmware

Protocol references: Linux [`btmtk.c`](https://github.com/torvalds/linux/blob/master/drivers/bluetooth/btmtk.c)
(ISC, MediaTek Inc.) and the MT7925 register/firmware sequence documented in
[`WTLMtkBluetooth`](https://github.com/watchthelight-labs/WTLMtkBluetooth).
This repository's engine is an independent C implementation of that protocol.
The kernel adapter uses FreeBSD's exported `ubt_driver` interface.

The bundled firmware is the `_1_1` ROM variant extracted from the host's Fedora
firmware package `mt7xxx-firmware-20261019-1.fc45`. Other ROM revisions are rejected. Redistribution terms are
in `firmware/LICENCE.mediatek`. SHA256:

```text
be7c18e37221e277baaef853be3a0ba930138ee879f336ff7b185e79ab09a5c9  BT_RAM_CODE_MT7925_1_1_hdr.bin
```
