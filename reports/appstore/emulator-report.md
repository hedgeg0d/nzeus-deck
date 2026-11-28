# App Store emulator test report

## Dry run (2026-11-28)

A first run of `tools/appstore/emulator_test.sh` on the 23 starter programs from
the design (section 8), to prove the test works and to measure how long it takes.
The full run over the whole candidate list (10,195 packages) is a separate step;
its counts and failure list will be added here.

Setup: WSL Ubuntu, 32 CPUs, 16 packages at the same time (the default, CPUs / 2),
Debian 12 mipsel under qemu-mipsel, an overlay mount on the kept NZEUS build root
for every package, one shared download cache per worker.

Result: **23 of 23 ok** (0 install-failed, 0 crash, 0 hang, 0 missing-lib).

| Package | Version | Result | Seconds |
|---|---|---|---|
| 2048 | 0.20220905.1556-1 | ok | 7.1 |
| avrdude | 7.1+dfsg-3 | ok | 7.7 |
| bastet | 0.43-7+b1 | ok | 18.8 |
| btop | 1.2.13-1 | ok | 7.2 |
| cmatrix | 2.0-3 | ok | 7.5 |
| git | 1:2.39.5-0+deb12u3 | ok | 13.4 |
| htop | 3.2.2-2 | ok | 4.5 |
| mc | 3:4.8.29-2 | ok | 11.0 |
| minicom | 2.8-2 | ok | 7.1 |
| moon-buggy | 1:1.0.51-13 | ok | 9.2 |
| mpg123 | 1.31.2-1+deb12u1 | ok | 12.9 |
| ncdu | 1.18-0.2 | ok | 7.1 |
| nethack-console | 3.6.6-3+b2 | ok | 10.8 |
| ninvaders | 0.1.1-4.1 | ok | 7.5 |
| nmap | 7.93+dfsg1-1 | ok | 11.3 |
| nudoku | 2.1.0-0.1 | ok | 7.1 |
| python3-numpy | 1:1.24.2-1+deb12u1 | ok | 17.6 |
| python3-serial | 3.5-1.1 | ok | 6.7 |
| sl | 5.02-1 | ok | 12.2 |
| tmux | 3.3a-3 | ok | 6.6 |
| tty-solitaire | 1.3.1-1+b1 | ok | 4.8 |
| vim | 2:9.0.1378-2+deb12u2 | ok | 9.1 |
| w3m | 0.5.3+git20230121-2 | ok | 6.5 |

Time: whole run 30 s wall clock for 23 packages (including one `apt-get update`);
per package mean 9.3 s, fastest 4.5 s, slowest 18.8 s (bastet, numpy). These
packages were already downloaded by an earlier trial run, so they show install
and start-check time with a warm cache.

Estimate for the full run (10,195 packages, 16 at a time): 10,195 x 9.3 s / 16 =
about 1.6 hours with small, cached packages. Bigger packages and a cold download
cache will cost more, so plan for roughly 3 to 8 hours.

### What the dry run showed

- Bastet (a full-screen game) ignores `--version`, `--help` and `-h`: it starts
  and draws its screen and waits for a key. A first version of the test called that
  a hang. The test now counts a program that is still running at the 10 second
  limit **and has printed output** as started; a program that printed nothing is
  still a hang. `NZ_APPTEST_STRICT_HANG=1` turns this off.
- The checks can fail: a catalog line with a command that does not exist, a Python
  module that does not exist and a package that does not exist gave `install-failed`,
  `missing-lib` and `install-failed`.
- Stopping the script (Ctrl-C or kill) unmounts and deletes every test copy, and
  starting it again continues with the packages that have no result yet.

### The sandbox

Package install scripts run as root, so every step of the test runs in a sandbox
(`tools/appstore/emulator_enter.py`): its own mount, process, IPC and network
worlds (only the download step, where no package code runs, uses the network), no
PC folders or real devices, only nine Linux capabilities, a system call filter
(seccomp: no vsock, no new user namespaces, no io_uring, no kernel keyring, no
module-loading socket types), covered parts of `/proc`, a 3 GB memory disk as the
copy's writable layer, and cgroup limits (4 GiB and 1024 processes per worker,
60% of the PC's memory for all workers together). `NZ_APPTEST_PROBE=1` tries the
escapes and shows each one refused.

Re-run of the dry run with the sandbox: **23 of 23 ok**, 33 s wall clock, 16 at a
time.
