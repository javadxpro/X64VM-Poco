# M2 Runbook — Windows x64 install path

How the Windows-install machinery works, what is verified, and the exact
on-device test (T-D-W) for a real Poco X3 Pro.

## Pipeline (implemented)

```
pick ISO (SAF) ──copy──► filesDir/isos/*.iso
                              │
qemu-img create -f qcow2 ──► filesDir/vm/disk.qcow2   (32/64/128 GB thin)
                              │
VmConfig(boot auto) ──► -boot order=dc (ISO attached) / order=c (disk only)
                        -drive if=ide,format=qcow2   ← AHCI on q35:
                          Windows has built-in storahci.sys, so Setup sees
                          the disk without third-party drivers
                        -drive if=ide,media=cdrom,readonly=on (the ISO)
                        OVMF pflash (code ro + writable vars → NVRAM entries)
                              │
QMP: query-block · input-send-event · screendump · stop/cont/quit
```

Key decisions:
- **AHCI, not virtio-blk**, for the install disk — Windows Setup has no
  virtio driver; the disk must be visible with stock drivers.
- **boot=auto** → `order=dc` while an ISO is attached (installer wins),
  `order=c` after the ISO is removed. After Windows finishes the last
  setup reboot, remove the ISO (Stop → ISO: none → Start) to boot the disk.
- **ISO is copied into app storage** (QEMU needs a seekable path; content
  URIs are not). Free-space guard: needs 2× ISO size.
- **QCOW2 thin images** — a 128 GB "virtual" Windows disk occupies only
  metadata + written sectors.

## Verified in this repo (host, actual runs)

`./scripts/run-m2-test.sh` → **ALL PASS** (17 checks):
create_qcow2 → qemu-img info · dummy ISO + OVMF fixtures · config validate ·
boot order=dc · AHCI drive arg · cdrom arg · QMP start · firmware log ·
query-block lists disk+ISO · key/rel/btn input events · screendump →
PPM → RGBA · stop + ESRCH reap.

## Not yet verified (needs real Windows ISO / device)

| Test | What | Where |
|---|---|---|
| T-D-W1 | Windows 10/11 x64 Setup reaches "Where do you want to install Windows?" and sees the AHCI disk | Poco device |
| T-D-W2 | Install completes; NVRAM boot entry written; disk boots without ISO | Poco device |
| T-D-W3 | Input: typing + mouse in Setup via forwarded keyboard/touch | Poco device |
| T-D-W4 | Thermal guard: `THERMAL_STATUS_SEVERE` auto-pauses during long file copy | Poco device |

## Known M2 limitations (honest list)

- Keyboard map is the common subset (letters/digits/nav/F-keys/modifiers);
  full IME/symbol-shift handling is later work.
- Display = QMP screendump (default 4 fps) — functional, not fast;
  M4 replaces the producer with virtio-gpu + Adreno path.
- No networking, sound, or snapshots in M2 (M3).
- One ISO copy at a time; picking a new ISO rebuilds the session.
- Windows activation/drivers beyond AHCI storage are out of scope here.
