# MediaTek MT7925 (RZ717) Wi-Fi & Bluetooth Drivers for FreeBSD 15.x

Out-of-tree FreeBSD kernel modules, firmware package, and FreeBSD port providing both **Wi-Fi** (`mt76_core.ko` + `if_mt7925.ko`) and **Bluetooth** (`ng_ubt_mtk.ko` + `mt7925_bt_fw.ko`) support for the **MediaTek MT7925 (RZ717)** combo card on unmodified stock **FreeBSD 15.1-RELEASE**, **15.2**, and **`stable/15`**.

## Supported Hardware & OS Versions

- **PCIe Wi-Fi function:** Vendor `0x14c3`, Device `0x0717` (RZ717) and `0x7925` (`MT7925`) via `mt7925_pci` (`if_mt7925.ko`)
- **USB Bluetooth function:** Vendor `0x0e8d`, Product `0x0717` (`MediaTek Inc. WirelessDevice`) via `ng_ubt_mtk.ko`
- **Target OS:** Unmodified stock FreeBSD `15.1-RELEASE` (`amd64`), verified across `GENERIC`, `GENERIC-KASAN`, and `GENERIC-KMSAN` kernels, and CI build/smoke-tested across `releng/15.1`, `releng/15.2`, and `stable/15`

## Repository Layout

| Path | Purpose |
| :--- | :--- |
| [`Makefile`](Makefile) | Top-level BSD build across Wi-Fi modules, BT module, and BT firmware module |
| [`sys/modules/mt76/core/`](sys/modules/mt76/core/Makefile) | Builds `mt76_core.ko` (shared `mt76` core, 32-bit `bus_dma` staging/RX rings) |
| [`sys/modules/mt76/mt7925/`](sys/modules/mt76/mt7925/Makefile) | Builds `if_mt7925.ko` (`mt7925_pci` PCIe Wi-Fi driver) |
| [`sys/contrib/dev/mediatek/mt76/`](sys/contrib/dev/mediatek/mt76/) | Patched FreeBSD `mt76` + `mt7925` Wi-Fi sources + native `rx_dma.h` |
| [`bt/`](bt/) | Builds `ng_ubt_mtk.ko` (`mt7925.c` firmware protocol engine + `ng_ubt_mtk.c` USB HCI adapter) |
| [`firmware/`](firmware/) | Builds `mt7925_bt_fw.ko` and stores `WIFI_*` / `BT_*` `_1_1` firmware binaries + `LICENCE.mediatek` |
| [`ports/net/mediatek-mt7925-kmod/`](ports/net/mediatek-mt7925-kmod/) | FreeBSD port installing all 4 `.ko` modules + Wi-Fi firmware |
| [`tests/`](tests/) | Host & FreeBSD ASan/UBSan/libFuzzer unit suites (`check.sh`, `check-adapter.sh`, `fuzz_mt7925.c`) |
| [`ISSUES.md`](ISSUES.md) | Tracked hardware/sanitizer bugs and verification records |

---

## Prerequisites (FreeBSD Target Host)

Kernel modules require FreeBSD kernel sources matching the exact running kernel version and patch level:

- **PkgBase systems:**
  ```sh
  sudo pkg install -r FreeBSD-base FreeBSD-src-sys
  freebsd-version -kru
  ```
- **Traditional (`src.txz`) systems:** ensure `/usr/src/sys/conf/kern.opts.mk` exists and matches `uname -r`.

---

## Building and Installing via the FreeBSD Port (`ports/net/mediatek-mt7925-kmod`)

The FreeBSD port lives under [`ports/net/mediatek-mt7925-kmod/`](ports/net/mediatek-mt7925-kmod/).

### 1. Fetch the repository (or port + distfile)

Option A — Clone the repository directly onto FreeBSD:

```sh
git clone https://github.com/VaultBSD/mediatek-mt7925.git
cd mediatek-mt7925/ports/net/mediatek-mt7925-kmod
```

Option B — Integrate into `/usr/ports` using a tagged GitHub release tarball:

```sh
cp -R ports/net/mediatek-mt7925-kmod /usr/ports/net/
cd /usr/ports/net/mediatek-mt7925-kmod
make makesum   # When updating DISTVERSION against a published GitHub release tag
```

*(When building inside a checked-out repo without a published tarball on CDN yet, pass `NO_CHECKSUM=yes` or stage the archive cleanly as described below.)*

### 2. Build, QA, and Install the Port

Using a local source tarball created from a clean repository checkout (`git archive`) or fetched via `GH_ACCOUNT`/`GH_PROJECT`:

```sh
# Optional: create distfile from the local checkout if offline / pre-tag
mkdir -p /usr/ports/distfiles
git -C ../.. archive --format=tar.gz --prefix=VaultBSD-mediatek-mt7925-v0.1.0/ HEAD \
    -o /usr/ports/distfiles/VaultBSD-mediatek-mt7925-v0.1.0_GH0.tar.gz

# Lint and run full FreeBSD port QA checks
DEVELOPER=yes portlint -AC
make NO_CHECKSUM=yes DEVELOPER=yes stage check-plist stage-qa package

# Install the port directly (or install the generated .pkg)
sudo make NO_CHECKSUM=yes install clean
# or:
# sudo pkg add -f work/pkg/mediatek-mt7925-kmod-*.pkg
```

The port installs:
- Kernel modules into `KMODDIR` (typically `/boot/modules/`):
  - `mt76_core.ko`
  - `if_mt7925.ko`
  - `ng_ubt_mtk.ko`
  - `mt7925_bt_fw.ko`
- Wi-Fi firmware images into `/boot/firmware/mediatek/mt7925/`:
  - `WIFI_MT7925_PATCH_MCU_1_1_hdr.bin`
  - `WIFI_RAM_CODE_MT7925_1_1.bin`

### 3. Uninstall / Clean

```sh
sudo pkg delete -y mediatek-mt7925-kmod
```

If `/boot/firmware` or `/boot/modules` has stock files alongside custom modules, `pkg delete` cleanly removes only the files and empty subdirectories owned by `mediatek-mt7925-kmod`.

---

## Standalone Source Build & Sanitizer Builds

To build directly from the repository root without the ports framework:

```sh
make -j$(sysctl -n hw.ncpu) SYSDIR=/usr/src/sys
```

To build for a custom kernel config such as `GENERIC-KASAN` or `GENERIC-KMSAN`, pass `KERNBUILDDIR`:

```sh
make -j$(sysctl -n hw.ncpu) SYSDIR=/usr/src/sys \
    KERNBUILDDIR=/usr/obj/usr/src/amd64.amd64/sys/GENERIC-KASAN
```

To install manually into `/boot/modules/` and `/boot/firmware/mediatek/mt7925/`:

```sh
sudo install -d /boot/modules /boot/firmware/mediatek/mt7925
sudo install -m 0555 sys/modules/mt76/core/mt76_core.ko /boot/modules/
sudo install -m 0555 sys/modules/mt76/mt7925/if_mt7925.ko /boot/modules/
sudo install -m 0555 bt/ng_ubt_mtk.ko /boot/modules/
sudo install -m 0555 firmware/mt7925_bt_fw.ko /boot/modules/
sudo install -m 0444 firmware/WIFI_MT7925_PATCH_MCU_1_1_hdr.bin \
    firmware/WIFI_RAM_CODE_MT7925_1_1.bin /boot/firmware/mediatek/mt7925/
sudo kldxref /boot/modules
```

---

## Kernel Module Interface

### Kernel Modules & Firmware Assets

| Component | Path | Dependencies | Role |
| :--- | :--- | :--- | :--- |
| `mt76_core.ko` | `/boot/modules/mt76_core.ko` | `linuxkpi`, `linuxkpi_wlan` | Core `mt76` queue/DMA/MCU engine with 32-bit native `bus_dma` RX & MCU staging rings |
| `if_mt7925.ko` | `/boot/modules/if_mt7925.ko` | `mt76_core`, `firmware` | PCIe driver `mt7925_pci` (`0x14c3:0x0717`, `0x14c3:0x7925`), D3 suspend/resume, reset recovery |
| `mt7925_bt_fw.ko` | `/boot/modules/mt7925_bt_fw.ko` | `firmware` | Kernel firmware module registering image `mt7925_bt` (`BT_RAM_CODE_MT7925_1_1_hdr.bin`) |
| `ng_ubt_mtk.ko` | `/boot/modules/ng_ubt_mtk.ko` | `ng_ubt`, `mt7925_bt_fw` | USB HCI adapter for `0x0e8d:0x0717` with WMT/CONNV3 setup, power-off, and reset recovery |
| Wi-Fi patch FW | `/boot/firmware/mediatek/mt7925/WIFI_MT7925_PATCH_MCU_1_1_hdr.bin` | Loaded by `if_mt7925` via `firmware(9)` | MT7925 MCU ROM patch (`_1_1`) |
| Wi-Fi RAM FW | `/boot/firmware/mediatek/mt7925/WIFI_RAM_CODE_MT7925_1_1.bin` | Loaded by `if_mt7925` via `firmware(9)` | MT7925 WM/WA runtime RAM firmware (`_1_1`) |

### Boot Configuration (`/boot/loader.conf` & `/etc/rc.conf`)

Add the Bluetooth modules to `/boot/loader.conf` so `ng_ubt_mtk` attaches at USB probe before stock `ng_ubt` can claim `0x0e8d:0x0717` without firmware:

```text
ng_ubt_load="YES"
mt7925_bt_fw_load="YES"
ng_ubt_mtk_load="YES"
```

Configure automatic Wi-Fi loading, interface creation, and Bluetooth daemon startup in `/etc/rc.conf`:

```sh
sudo sysrc kld_list+="/boot/modules/mt76_core.ko /boot/modules/if_mt7925.ko"
sudo sysrc wlans_mt7925_pci0="wlan0"
sudo sysrc ifconfig_wlan0="WPA SYNCDHCP"
sudo sysrc hcsecd_enable="YES"
```

Ensure `/boot/modules` precedes `/boot/kernel` in `kern.module_path` (default on FreeBSD 15.1: `/boot/kernel;/boot/modules;/boot/dtb;/boot/dtb/overlays` — when loading out-of-tree modules manually with `kldload`, pass explicit `/boot/modules/<name>.ko` paths if a stock module of the same name exists in `/boot/kernel`).

### Sysctls & Module Tunables

Observed live sysctl/tunable nodes exposed when loaded on FreeBSD `15.1-RELEASE-p7`:

| Sysctl / Tunable | Type / Default | Scope | Description |
| :--- | :--- | :--- | :--- |
| `net.wlan.devices` | String (RO) | `net80211` | Lists attached 802.11 parent devices (shows `mt7925_pci0` when ready for VAP creation) |
| `dev.mt7925_pci.0.%driver` | `mt7925_pci` | Device tree | Attached `newbus` driver instance for `pci0:4:0:0` (`vendor=0x14c3 device=0x0717`) |
| `dev.mt7925_pci.0.%desc` | `MediaTek MT7925 Wi-Fi 7 Wireless` | Device tree | Device description string |
| `compat.linuxkpi.mt7925_pci_disable_aspm` | `0` (`bool`, `0644`) | `if_mt7925` (`disable_aspm` modparam) | Set to `1` to disable PCIe ASPM L0s/L1 if a platform PCIe root complex misbehaves |
| `compat.linuxkpi.mt7925_disable_clc` | `0` (`bool`, `0644`) | `if_mt7925` (`disable_clc` modparam) | Set to `1` to disable MT7925 Channel Limit Control (`CLC`) tables |
| `net.bluetooth.usb_isoc_enable` | `1` (`RWTUN`) | Stock `ng_ubt` | Enables (`1`) or disables (`0`) USB isochronous SCO altsetting; verified safe on teardown with both `0` and `1` |
| `compat.linuxkpi.80211.*` | Integer (`0`) | Stock LinuxKPI 802.11 | Standard FreeBSD LinuxKPI 802.11 knobs (`debug`, `hw_crypto`, `tkip`, `order_scanlist`) |

---

## Operational Guide & Recovery

### Manual Wi-Fi Bring-Up & Verification

```sh
sudo kldload /boot/modules/mt76_core.ko
sudo kldload /boot/modules/if_mt7925.ko

# Firmware init runs asynchronously; wait until net.wlan.devices lists mt7925_pci0
sysctl net.wlan.devices

sudo ifconfig wlan0 create wlandev mt7925_pci0
sudo ifconfig wlan0 up
sudo ifconfig wlan0 scan
sudo wpa_supplicant -B -i wlan0 -c /etc/wpa_supplicant.conf
sudo dhclient wlan0
```

### Manual Bluetooth Bring-Up & Verification

Load `mt7925_bt_fw.ko` and `ng_ubt_mtk.ko` before plugging the USB device (or reset the device afterward):

```sh
sudo kldload ng_ubt
sudo kldload /boot/modules/mt7925_bt_fw.ko
sudo kldload /boot/modules/ng_ubt_mtk.ko

usbconfig                       # Identify ugenN.M for MediaTek 0e8d:0717
sudo usbconfig -d ugen0.2 reset # Triggers probe + firmware download if already attached

sudo service bluetooth onerestart ubt0
sudo hccontrol -n ubt0hci read_local_version_information
sudo hccontrol -n ubt0hci read_bd_addr
sudo hccontrol -n ubt0hci inquiry
```

Expected kernel log line on attach:
```text
ubt0: MT7925 firmware initialized; attaching USB HCI
```

### Power Management (`D3` Suspend / Resume) & Recovery

- **PCIe D3 suspend/resume:** Tested live via `devctl suspend pci0:4:0:0` -> `devctl resume pci0:4:0:0`. `if_mt7925` enters `MT76` deep sleep / `hif_suspend`, drains DMA/TX/NAPI, and resumes association cleanly.
- **Unloading Wi-Fi cleanly:** destroy VAPs before unloading:
  ```sh
  sudo ifconfig wlan0 destroy
  sudo kldunload if_mt7925
  sudo kldunload mt76_core
  ```
- **Bluetooth WMT recovery:** `ng_ubt_mtk` powers down the radio through an interrupt-backed WMT session on detach (`mtk_with_intr`) and automatically executes CONNV3 UHW subsystem reset recovery on `EPROTO`/`ETIMEDOUT` during probe if the controller state was previously wedged on live VBUS.

---

## Unit Tests, Fuzzing & CI

### Running Host & FreeBSD Unit Suites

```sh
# Engine & Wi-Fi helper tests (ASan + UBSan + LLVM coverage, Linux or FreeBSD):
CC=clang sh tests/check.sh

# Live-adapter Netgraph/USB mock suite (FreeBSD with kernel sources):
sh tests/check-adapter.sh
```

Latest measured coverage:
- [`bt/mt7925.c`](bt/mt7925.c) (`tests/check.sh`): **271/271 regions (100.00%), 11/11 functions (100.00%), 225/225 lines (100.00%), 152/152 branches (100.00%)**
- [`bt/ng_ubt_mtk.c`](bt/ng_ubt_mtk.c) (`tests/check-adapter.sh`): **91/91 regions (100.00%), 11/11 functions (100.00%), 119/119 lines (100.00%), 34/34 branches (100.00%)**
- LibFuzzer harness [`tests/fuzz_mt7925.c`](tests/fuzz_mt7925.c) (`-runs=50000` in CI) + Wi-Fi logic unit tests [`tests/test_wifi.c`](tests/test_wifi.c)

### GitHub Actions Workflows

- [`.github/workflows/ci.yml`](.github/workflows/ci.yml): runs Ubuntu `shellcheck`, Python syntax/loopback checks, `tests/check.sh`, 50,000-run libFuzzer check, plus FreeBSD VM matrix builds across `releng/15.1` (`GENERIC`, `GENERIC-KASAN`, `GENERIC-KMSAN`), `releng/15.2`, and `stable/15`, live `kldload`/`kldunload` 3x module smoke tests, `tests/check-adapter.sh`, and `portlint`/`stage`/`check-plist`/`stage-qa`/`package` checks.
- [`.github/workflows/release.yml`](.github/workflows/release.yml): builds release artifacts and checksums on version tags.

---

## Hardware Qualification Results (QEMU PCIe + USB Passthrough)

All physical tests ran on `FreeBSD 15.1-RELEASE-p7 amd64` inside QEMU (`10 GiB` RAM, PCIe `08:00.0` `14c3:0717` + USB `0e8d:0717` passthrough) paired against a peer laptop (`flowx13` over Wi-Fi `192.168.1.95` <-> `192.168.1.126` and Bluetooth `04:68:74:9d:f5:04` <-> `b0:60:88:ae:1b:c1`):

| Kernel Config | Wi-Fi TCP Stress (SHA-256 Verified) | Bluetooth L2CAP Stress | Concurrent Wi-Fi + BT Coexistence | Lifecycle, PM & Reset | Error / Sanitizer Audit |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **`GENERIC`** | **384 MiB** total: `64 MiB` TX (`11.17 Mbps`), `64 MiB` RX (`22.02 Mbps`), 4 parallel bidirectional streams (`2x64 MiB` TX + `2x64 MiB` RX) | `l2ping` `10/10` (`0%` loss); **2 MiB** bidirectional (`2048x512 B`: `0.509` / `0.508 Mbit/s`) | **>65 s** simultaneous: `3x32 MiB` bidirectional Wi-Fi (`96 MiB`) + `3x512x512 B` bidirectional BT (`0.194–0.235 Mbit/s`) | 3x Wi-Fi reconnect, D3 `suspend`/`resume`, 10x rapid Wi-Fi reload + active-VAP unload; 5x BT reload, warm USB reset, live `virsh` BT hotplug, `usb_isoc_enable=1` 2x | `netstat`: `Ierrs: 0 -> 0`, `Oerrs: 16 -> 16` (+`0` errors across stress + coex); zero panics |
| **`GENERIC-KASAN`** | **256 MiB** total: `64 MiB` TX (`11.92 Mbps`), `64 MiB` RX (`22.36 Mbps`), 4 parallel bidirectional streams (`2x32 MiB` TX + `2x32 MiB` RX) | `l2ping` `5/5` (`0%` loss); **1 MiB** bidirectional (`1024x512 B`: `0.495` / `0.547 Mbit/s`) | **35 s** simultaneous: `2x32 MiB` bidirectional Wi-Fi + `3x512x512 B` BT (`0.177–0.199 Mbit/s`) | D3 `suspend`/`resume` + `ping 3/3`, 3x Wi-Fi reload; BT warm USB reset, 3x BT reload, `usb_isoc_enable=0` reload + `l2ping 3/3` | `netstat`: `179.4 MB` RX / `186.0 MB` TX (`Ierrs: 0`, `Oerrs: 0`); **zero** `KASAN:`, `WITNESS`, `KASSERT`, or LOR findings |
| **`GENERIC-KMSAN`** | **96 MiB** total (`panic_on_violation=0`, `disabled=0`): `32 MiB` TX (`1.34 Mbps`), `32 MiB` RX (`1.92 Mbps`), 2 parallel bidirectional streams (`16 MiB` TX `0.71 Mbps` + `16 MiB` RX `1.62 Mbps`) | Under **strict `panic_on_violation=1`**: `l2ping` `5/5`, `512x512 B` bidirectional L2CAP (`1.518` / `1.489 Mbit/s`) | **25 s** simultaneous: `4 MiB` bidirectional Wi-Fi + `4x512x512 B` BT (`0.482–0.500 Mbit/s`) | BT warm USB reset + 2x BT reload under `panic_on_violation=1`; Wi-Fi D3 `suspend`/`resume` + `ping 3/3` (see stock KMSAN notes below) | `netstat`: `61.1 MB` RX / `60.3 MB` TX (`Ierrs: 0`, `Oerrs: 0`); **zero** `MSan:` or `WITNESS` reports in our modules |

### Known Stock FreeBSD 15.1 Stack Notes

1. **6 GHz Wi-Fi channels (`linux_80211.c`):** Stock FreeBSD `15.1-RELEASE` LinuxKPI returns `0` for 6 GHz channel numbers; 2.4 GHz and 5 GHz bands operate normally, while 6 GHz association requires upstream FreeBSD `linux_80211` support.
2. **Bluetooth profiles:** `ng_ubt_mtk` provides controller firmware initialization and HCI transport over FreeBSD's Netgraph Bluetooth stack (`ng_hci`, `ng_l2cap`, `ng_btsocket`); upper-layer profiles (`hcsecd`, HID, L2CAP, BLE) depend on base FreeBSD support.
3. **`GENERIC-KMSAN` stock kernel interactions (see [`ISSUES.md`](ISSUES.md)):**
   - Stock FreeBSD `15.1-RELEASE-p7` `/usr/src/sys/kern/subr_msan.c:1203` trips a false-positive `MSan: Uninitialized memory in atomic_cmpset_int():args, offset 12` inside stock `net80211`'s `_ieee80211_free_node+0x241` (`ieee80211_node_dectestref`). Disabling panic-on-violation (`sysctl debug.kmsan.panic_on_violation=0`) keeps KMSAN active (`debug.kmsan.disabled=0`) and confirms **zero** `MSan:` reports inside `mt76_core.ko`, `if_mt7925.ko`, `ng_ubt_mtk.ko`, or `mt7925_bt_fw.ko`.
   - After sustained KMSAN transfers, wired shadow allocations leave ~5.2 MB free below 4 GiB (`vm.phys_free` `FREE LIST 1`), causing subsequent `kldload if_mt7925.ko` reloads to cleanly abort with `ENOMEM` (`12`) when allocating `< 4 GiB` RX DMA rings (`active_bpages: 0`, zero leaks or panics).

---

## Sources, Firmware & Licensing

- **Kernel driver code:** BSD-2-Clause / ISC (FreeBSD `mt76`/`mt7925` tree, `bt/` adapter & engine, `ports/` packaging).
- **Bluetooth protocol references:** Linux [`btmtk.c`](https://github.com/torvalds/linux/blob/master/drivers/bluetooth/btmtk.c) and MT7925 register sequence documented in [`WTLMtkBluetooth`](https://github.com/watchthelight-labs/WTLMtkBluetooth).
- **Bundled `_1_1` firmware binaries:** Redistribution governed by [`firmware/LICENCE.mediatek`](firmware/LICENCE.mediatek):

```text
be7c18e37221e277baaef853be3a0ba930138ee879f336ff7b185e79ab09a5c9  firmware/BT_RAM_CODE_MT7925_1_1_hdr.bin
8eb46014d2a6b4124472eee7476d995008a6f40b1daffef87eb42f30d98699e1  firmware/WIFI_MT7925_PATCH_MCU_1_1_hdr.bin
23ff53b4bb639b30481e2e06bb1688569ad1ba971b897936db539882abfbd120  firmware/WIFI_RAM_CODE_MT7925_1_1.bin
```

## Releasing & Publishing FreeBSD Ports

- **Port origin(s) in `VaultBSD/ports`:** `net/mediatek-mt7925-kmod`
- **Published target coverage (`poudriere/pkglist`):** `releng-15.1` (`!releng-15.2,stable-15,current-16` in `poudriere/pkglist`)

This repository contains only source code and release tags (`vX.Y.Z`). Port definitions (`Makefile`, `distinfo`, `pkg-plist`) live in [`VaultBSD/ports`](https://github.com/VaultBSD/ports), and [`VaultBSD/ports-publisher`](https://github.com/VaultBSD/ports-publisher) builds the overlay packages with `poudriere` on the FreeBSD builder (`[self-hosted, freebsd, poudriere]`), signs the `pkg` catalogue with **ML-DSA-87**, and publishes atomically to Cloudflare R2 (`https://ports.vaultbsd.org/`).

### One-Time Builder Prerequisites

1. `VaultBSD/ports-publisher` (`main` branch) must have secrets `PKG_SIGNING_KEY`, `R2_ACCESS_KEY_ID`, `R2_SECRET_ACCESS_KEY`, `PORTS_REPO_TOKEN` (`Contents: Read-only` on `VaultBSD/ports`) and repository variables `CLOUDFLARE_ACCOUNT_ID` and `R2_BUCKET`.
2. Bootstrap the `poudriere` jails and base ports trees once on the FreeBSD builder (idempotent; first run builds world from `src.git` per target):

   ```sh
   gh workflow run setup-builder.yml -R VaultBSD/ports-publisher --ref main -f ports_ref=main
   ```

### End-to-End Release Flow (Source Update -> Published Package)

1. **Merge source changes and push a release tag in this repository**

   ```sh
   git tag v0.1.1
   git push origin v0.1.1
   ```

2. **Bump the port and regenerate `distinfo` in `VaultBSD/ports`**

   Trigger the manual `bump.yml` workflow (runs on the FreeBSD builder because `make makesum` needs `/usr/ports`, then opens a PR in `VaultBSD/ports`):

   ```sh
   gh workflow run bump.yml -R VaultBSD/ports \
     -f origin=net/mediatek-mt7925-kmod \
     -f tag=v0.1.1
   ```

   Or run locally on a FreeBSD host inside a checkout of `VaultBSD/ports`:

   ```sh
   sh scripts/bump-port.sh net/mediatek-mt7925-kmod v0.1.1
   ```

3. **Review and merge the PR in `VaultBSD/ports`**

   Confirm `Check ports tree` (`check.yml`) passes on the PR, review the `Makefile`/`distinfo`/`pkg-plist` diff, and merge into `main`.

4. **Build, sign, and publish with `VaultBSD/ports-publisher` (`publish.yml`)**

   Always run `publish.yml` against `VaultBSD/ports-publisher` `main` (all builds run on `[self-hosted, freebsd, poudriere]`):

   - **Dry run (build and ML-DSA-87 sign without uploading to R2):**

     ```sh
     gh workflow run publish.yml -R VaultBSD/ports-publisher --ref main \
       -f target=releng-15.1 \
       -f ports_ref=main \
       -f publish=false
     ```

   - **Real publish to `https://ports.vaultbsd.org/` (all enabled targets, or replace `all` with `releng-15.1`):**

     ```sh
     gh workflow run publish.yml -R VaultBSD/ports-publisher --ref main \
       -f target=all \
       -f ports_ref=main \
       -f publish=true \
       -f refresh_jails=false \
       -f allow_partial=false
     ```

   - **Monitor the workflow run from the CLI:**

     ```sh
     gh run list -R VaultBSD/ports-publisher -w publish.yml -L 5
     gh run watch -R VaultBSD/ports-publisher
     ```

   **`publish.yml` inputs:**

   | Input | Default | Purpose |
   | --- | --- | --- |
   | `target` | `all` | Target to build (`all`, `releng-15.1`, `releng-15.2`, `stable-15`, `current-16`) |
   | `ports_ref` | `main` | Branch, tag, or commit SHA in `VaultBSD/ports` to check out |
   | `publish` | `true` | Upload to R2 (`false` performs a build-and-sign dry run only) |
   | `refresh_jails` | `false` | Update base ports trees and rebuild poudriere jails from `src.git` before building (slow) |
   | `allow_partial` | `false` | Continue publishing even if some listed origins fail or are missing (prunes them from R2) |

   Per target, `scripts/build-target.sh` mounts `VaultBSD/ports` as `-O vaultbsd-overlay`, runs `poudriere bulk`, keeps only VaultBSD `.pkg` files, and signs with `pkg repo ... mldsa:<PKG_SIGNING_KEY>`. When `publish=true`, `scripts/publish-r2.sh` validates the `$PKGSIGN:mldsa$` signature headers, syncs `All/*.pkg` first, uploads the signed catalogue with `meta.conf` last, and prunes stale `.pkg` files.

5. **Verify on a FreeBSD host**

   ```sh
   pkg update && pkg upgrade
   ```

### Adding & Publishing a New Port

1. Tag the new source repository release (e.g. `v0.1.0`).
2. Add `<category>/<port>/` (`Makefile` using `USE_GITHUB=yes`, `GH_ACCOUNT=VaultBSD`, `GH_TAGNAME=v${DISTVERSION}`, `pkg-descr`, `pkg-plist`, and `distinfo` generated on FreeBSD with `sh scripts/bump-port.sh --resum <category>/<port>`).
3. Register `<category>/<port>` (optionally `@flavor` and `!target,...` exclusions) in `poudriere/pkglist` inside `VaultBSD/ports`.
4. Run `sh scripts/check-tree.sh` and push your branch as a PR in `VaultBSD/ports`.
5. Run a **dry-run build** pointing at your PR branch (`ports_ref=<pr-branch>`) before merging:

   ```sh
   gh workflow run publish.yml -R VaultBSD/ports-publisher --ref main \
     -f target=releng-15.1 \
     -f ports_ref=<pr-branch> \
     -f publish=false
   ```

6. Once the dry run passes, merge the PR into `VaultBSD/ports` `main` and publish to R2:

   ```sh
   gh workflow run publish.yml -R VaultBSD/ports-publisher --ref main \
     -f target=all \
     -f ports_ref=main \
     -f publish=true
   ```
