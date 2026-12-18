# Redmi K30 5G (`picasso`, SM7250) Native iOS 16 Camera & LED Flash Design Spec

**Date:** 2026-12-19  
**Device:** Xiaomi Redmi K30 5G (`picasso`, Qualcomm SM7250 / Snapdragon 765G, 6 GB RAM, 128 GB UFS, MIUI 13 `V13.0.3.0.SGICNXM`)  
**Target OS:** UniXNU (`xnu-10063`, 4 KiB page tables, `arm64`) + `iPhone10,3` iOS 16.7.16 (`20H392`) userspace  
**Base Repository:** `minhtritt1996/UniXNU-picasso` @ `f3785ed7a16a97599342f06ac4281aec5aa9fb4a`  

---

## 1. Goal & Non-Goals

### Goal
Enable native iOS Camera and LED Flash / Control Center Flashlight functionality on Redmi K30 5G (`picasso`, SM7250) running unmodified Apple `iPhone10,3` iOS 16.7.16 (`20H392`) userspace (`mediaserverd` + `CMCapture.framework` + `Camera.app` + Control Center `AVFlashlight`) via zero-RootFS-edit `bindfs` overlays and clean-room XNU kernel drivers.

### Non-Goals (Out of Scope for Current Target)
- Cellular / SIM / Baseband data path (deferred).
- Apple hardware DSP ISP firmware (`CAMERA_ICP.elf` / BPS / IPE) — raw Bayer capture via VFE/VFE-Lite RDI0 + NEON SoftISP eliminates any need for proprietary `vendor` DSP blobs.
- Modifying sealed Apple `OS` or `Cryptex1,SystemOS` volumes directly.

---

## 2. Verified Hardware Map (`picasso.dtb` & `picasso-linux`)

### 2.1 Rear Dual-Tone LED Flash / Torch (`PM8150L` SPMI)
- **SPMI Arbiter v5**: `core = 0x0c440000` (`0x1100`), `cnfg/owners = 0x0c40a000`, `chnls (writer) = 0x0c600000` (`stride 0x10000 * apid`), `obsrvr (reader) = 0x0e600000` (`stride 0x80 * apid`), `ee = 0`. Accessed via existing `PicassoSpmi` (`picasso_spmi_read8` / `picasso_spmi_write8`).
- **Flash Peripheral**: `PM8150L` SID `5`, base `0xd300`, **PPID `0x5d3`** (`qcom,qpnp-flash-led-v2`, 3-ch MVFLASH `TYPE=0x18`, `SUBTYPE=0x04`).
- **Channels**: LED0 (`mask 0x1`) + LED1 (`mask 0x2`) ganged (`qcom,led-mask = 0x3`), LED2 disabled.
- **Current & Safety Limits**:
  - **Torch**: safe software cap **<= 300 mA** total (DT max 500 mA/ch), safety timer disabled for continuous torch, `ires-ua = 12500 uA`.
  - **Flash Strobe**: max **1500 mA**, hardware safety timer **`1280 ms`**, pure software SPMI strobe (`CHAN_TIMER 0x40+ch`, `ITARGET 0x43+ch`, `MODULE_EN 0x46` bit 7, `IRESOLUTION 0x47`, `CHAN_STROBE 0x49+ch`, `CHAN_EN 0x4c`).
  - Automatic off guard on `IOUserClient::clientClose()` / `free()`.

### 2.2 Camera Power Architecture
- **No external camera PMIC** (`PM8008` unpopulated/disabled on `i2c@98c000`).
- **5 RPMh Parent Rails** (via `cmd-db@0x80860000` + `picasso_rpmh_active_write`):
  - `smpa5` (`PM8150 S5A`, 1.8 V) — shared VIO + wide VANA2
  - `smpc8` (`PM8150L S8C`, 1.2 V) — VDIG/DVDD
  - `bobc1` (`PM8150L BOB`, 3.008–3.96 V) — VANA 2.8 V LDOs
  - `ldoa16` (`PM8150 L16A`, 2.8 V) — VCM autofocus actuators (`cam_vaf`)
  - `ldoa5` (`PM8150 L5A`, 0.88 V) — `csiphy0..3` (`vdd-csiphy-0p9`)
- **GPIO-Gated Fixed LDOs & TLMM eGPIO Requirement**:
  - TLMM base `0x0f000000`: `SOUTH = +0x100000`, `WEST = +0x500000`, `EAST = +0x900000`.
  - Shared VIO `gpio68` (EAST); wide VDIG `gpio45` (EAST); macro VANA `gpio56` (WEST); macro VDIG `pm8150l gpio12` (SID 4 `0xcb00`).
  - **WEST eGPIOs `122, 125, 126, 127`**: require setting **`egpio_enable = BIT(12)` (`0x1000`)** in `TLMM_GPIO_CFG` before APPS writes take effect.

### 2.3 Camera Sensors (All `19.2 MHz` MCLK) & CAMSS Pipelines
1. **Rear Ultra-Wide 8 MP — `OV8856` (`0x00885a`)**:
   - `cci1` (`0x0ac4b000`) master 0 (`gpio27/28`), I2C `0x10`, `MCLK2` `gpio15`, reset `gpio30`.
   - `csiphy0` (`0x0ace0000`, 2-lane D-PHY) -> `csid0` (`0x0acb3000`) -> `vfe0_rdi0` (`0x0acaf000+0x4000`), `3280x2464 SGRBG10`.
2. **Front Main 20 MP — `S5K3T2` (`0x3142`)**:
   - `cci0` (`0x0ac4a000`) master 0 (`gpio17/18`), I2C `0x56`, `MCLK0` `gpio13`, reset `gpio32`.
   - `csiphy2` (`0x0ace4000`, 4-lane D-PHY) -> `csid1` (`0x0acba000`) -> `vfe1_rdi0` (`0x0acb6000+0x4000`), `2592x1940 SGBRG10`.
3. **Rear Main 64 MP — `IMX686` (`0x0686`)**:
   - `cci0` (`0x0ac4a000`) master 1 (`gpio19/20`), I2C `0x1a`, `MCLK1` `gpio14`, reset `gpio29` (VCM `dw9800w` @ `0x0c`).
   - `csiphy1` (`0x0ace2000`, **3-trio C-PHY**) -> `csid-lite0` (`0x0acc8000`) -> `vfe-lite0_rdi0` (`0x0acc4000+0x4000`), `4624x3472 SRGGB10`.

### 2.4 CAMCC & APPS SMMU
- **`cam_cc` (`qcom,lito-camcc-v2`)**: `0x0ad00000` (`0x10000`), Zonda `cam_cc_pll2` v2.0 silicon settings; `titan_top_gdsc` `0x0ad0c1c4`, `ife_0_gdsc` `0x0ad0a004`, `ife_1_gdsc` `0x0ad0b004`.
- **`apps_smmu@15000000`**: Camera IFE/VFE SIDs collapse into single SMR **`SID = 0x800, MASK = 0x5e0`**, mapped via `ArmSmmu4K` Stage-1 4 KiB page tables (or isolated bypass CB) without disturbing USB/DPU/GPU/WLAN SMMU slots.
- **No `CAMERA_ICP.elf` required**: RDI0 DMA writes RAW10 frames directly to DRAM.

---

## 3. Architecture & Milestones

### Zero-Patch Userspace Integration (`mediaserverd` on iOS 16.7.16 `20H392`)
- On iOS 16, `mediaserverd` hosts `CMCapture.framework` (no `cameracaptured` daemon exists).
- Because `iPhone10,3` (`D22`) ships `H10ISP.mediacapture` inside the dyld shared cache, publishing `AppleH10CamIn` would load Apple's cached plugin instead of a `bindfs` overlay.
- Therefore, we inspect `20H392` `CMCapture.framework` (`FigCaptureGetCaptureDeviceCreateFunction`) to select a higher-priority `AppleH<n>CamIn` class whose `H<n>ISP.mediacapture` is **not** in the dyld shared cache, publish that IOKit nub in XNU (`NativeSandboxGrantProcess="mediaserverd"`), and mount our `H<n>ISP.mediacapture` overlay via read-only `bindfs`.

### Milestones
1. **Milestone 1 — Flash/Torch & Control Center Flashlight**:
   - Kernel SPMI v5 `PM8150L 0xd300` driver (`PPID 0x5d3`, torch cap <= 300 mA, strobe timer `1280 ms`, auto-off on client close) + `AppleH<n>CamIn` IOKit service (`TraceType` lightweight port + frame transport port).
   - Minimal `H<n>ISP.mediacapture` exposing rear `FigCaptureStream` `TorchLevel`/`TorchActive`/`FlashMode` properties -> validates `mediaserverd` plugin load and Control Center Flashlight on hardware.
2. **Milestone 2 — SM7250 CAMSS RAW10 Capture**:
   - XNU CAMSS driver (TLMM EAST/WEST + eGPIO `BIT(12)`, RPMh rails, `cam_cc` v2.0, `apps_smmu` SMR `0x800/0x5e0`, CCI, CSIPHY D-PHY/C-PHY, CSID, VFE/VFE-Lite RDI0 DMA ring).
   - Sequential hardware bring-up: `OV8856` -> `S5K3T2` -> `IMX686`, verifying real optical RAW10 frames.
3. **Milestone 3 — Native `Camera.app` Preview, Photo & Flash Sync**:
   - Complete `H<n>ISP.mediacapture` (`FigCaptureDevice`, `FigCaptureStream` output-handler protocol, NEON SoftISP RAW10 -> NV12/32BGRA + AE/AWB/CCM, `BWImageQueueSinkNode`/`BWPhotoEncoderNode`/`BWVideoCompressorNode` hooks, still flash strobe warmup & capture).

---

## 4. Non-Negotiable Hardware Safety Red Lines
1. **Mandatory Backup Gate**: Before flashing `userdata`, `modemst1`, `modemst2`, `fsg`, `fsc`, `persist`, `persistbak` and LUN 0/4/5 GPT headers MUST be backed up to `c:\Users\jinhechen\xnu-mi\backups\1366E89F\` via RAM-only `fastboot boot` Linux and verified non-empty, non-all-zero, and SHA-256 matched against on-device hashes.
2. **Strict Partition Protection**: NEVER flash or erase `boot`, `recovery`, `modem`, `modemst1`, `modemst2`, `fsg`, `fsc`, `persist`, `persistbak`, `xbl`, `abl`, `tz`, `hyp`, `super`, `dtbo`, or `vbmeta`. Only `fastboot flash userdata` is authorized after backup verification.
3. **RAM-Boot Only**: All test kernels boot strictly via `fastboot boot <image>`.
4. **No Backups in Git**: `backups/` stays strictly local and `.gitignore`'d.
