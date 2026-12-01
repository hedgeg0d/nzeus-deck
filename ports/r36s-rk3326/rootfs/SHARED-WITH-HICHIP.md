# Files shared with the HiChip port (to move into `core/` later)

`ports/README.md` says: files both consoles need move into `../core/` once a second
console needs them. This port is that second console. The move is **not done yet**:
it changes the HiChip port's release tooling, so it is a separate, reviewed step.
Until then this port keeps its own copies.

## Byte-identical in both ports (2026-11-28): 34 overlay files

```
etc/apt/apt.conf.d/90nzeus              etc/init.d/nzeus-usbnet
etc/apt/preferences.d/90nzeus-no-systemd etc/inittab
etc/default/halt                        etc/nzeus/autostart-modern
etc/default/locale                      etc/nzeus/inputrc
etc/default/nzeus-ssh                   etc/nzeus/usbnet-at-boot
etc/default/nzeus-usb-shell             etc/profile.d/nzeus.sh
etc/dpkg/dpkg.cfg.d/90nzeus-nodoc       etc/sysctl.d/90-nzeus.conf
etc/e2fsck.conf                         usr/local/bin/nzeus-deck
etc/hostname                            usr/local/bin/nzeus-status
etc/hosts                               usr/local/bin/usbnet-confirm
etc/init.d/nzeus-clock                  usr/local/bin/usbnet-down
etc/init.d/nzeus-data                   usr/local/bin/usbnet-up
etc/init.d/nzeus-modern                 usr/local/sbin/nzeus-clock
etc/init.d/nzeus-rootfs                 usr/local/sbin/nzeus-datamount
etc/init.d/nzeus-ssh                    usr/local/sbin/nzeus-rootcheck
etc/init.d/nzeus-usb                    usr/local/sbin/nzeus-usb-gadget
                                        usr/local/sbin/nzeus-usb-shell
                                        usr/local/sbin/nzeus-usbnet-boot
```

(`nzeus-deck` and `nzeus-rootcheck` became shareable with two small changes that
keep the HiChip behaviour identical: the screen name comes from
`/etc/nzeus/console.conf` when it exists, and `sdroot.conf` may list
`NZ_MAKE_READONLY` partitions.)

Different per port: `etc/fstab`, `etc/motd`, `etc/nzeus/sdroot.conf` (card layout).
This port only: `etc/modules`, `etc/nzeus/console.conf`.
HiChip only: `nzeus-ram`, `nzeus-voldown`, `nzeus-zram`, `nzeus-battlog`, the
`usb-host-*` and `wifi-up/down` wrappers.

## What a move must update (all in `ports/r36s-hichip/`)

- `rootfs/debian/apply-overlay.sh`: copy `core/` files first, then the port's overlay
- `rootfs/debian/build-debian.sh`: the apt/dpkg settings copied before packages,
  and the init-script enable-list check, read both folders
- `rootfs/debian/test-debian-pc.sh`: about 40 checks read files through `$OVL`
- `rootfs/debian/provenance.py`: records each installed file's source path (signed updates)
- `rootfs/buildroot/board/nzeus-r36s/post-build.sh`: shares the same overlay
- comments in `apps/nzeus-gui/app_settings.c` that name the old paths

**Proof required for the move:** the HiChip `apply-overlay.sh` output (a fake root
folder) must be byte-identical before and after, and every HiChip PC test must give
the same result as before.
