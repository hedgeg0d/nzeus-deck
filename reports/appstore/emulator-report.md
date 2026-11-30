# App Store emulator test report

## Dry run (2026-11-28)

A first run of `tools/appstore/emulator_test.sh` on the 23 starter programs from
the design (section 8), to prove the test works and to measure how long it takes.
The full run over the whole candidate list (10,195 packages) is at the end of this
report.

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

## Full run (2026-11-28)

The same test over the whole candidate list: **10,195 packages tested**.

| Result | Packages |
|---|---|
| ok | 9,985 |
| missing-lib | 88 |
| crash | 91 |
| install-failed | 23 |
| hang | 8 |

Only the 9,985 that came out **ok** were kept. The other 210 stay out of the store.
After a review, 56 of those 9,985 were taken out again (see "Rules added after the
full run" below), giving 9,929. The first console test then found Atomic Tanks
("Unable to start Allegro"): it printed its credits, so the emulator counted it as
started. The screen rule now also matches whole families of graphics libraries by
name (Allegro, SDL 1, pygame, gtkmm, FLTK, GL/GLU, Vulkan, DirectFB and more), which
took out 58 more, so `core/deck-modern/appstore/catalog.tsv` lists **9,871**
(6,551 programs and 3,320 Python libraries).
Every row has label S (Should run) until the owner tries programs on a real console
and fills `tools/appstore/tested.txt`.

Failures by kind (package names from the results file):

**missing-lib** (88): 0install-core, afnix, batalert, cadabra2, haskell-misfortune, ippsample, nss-updatedb, python3-aiopg, python3-aioxmlrpc, python3-branca, python3-catalogue, python3-cmor, python3-coda, python3-concurrent-log-handler, python3-cppy, python3-defconqt, python3-django-bitfield, python3-django-etcd-settings, python3-django-formtools, python3-django-model-utils, python3-django-netfields, python3-django-push-notifications, python3-djangorestframework-flex-fields, python3-djangorestframework-simplejwt, python3-dxchange, python3-dxfile, python3-dynaconf, python3-enzyme, python3-fasttext, python3-flake8-blind-except, python3-flask-api, python3-flask-seeder, python3-flask-talisman, python3-gau2grid, python3-gflanguages, python3-gnucap, python3-gnucash, python3-hfst, python3-httpsig, python3-hug, python3-importmagic, python3-isbnlib, python3-isospec, python3-libmodernize, python3-libnatpmp, python3-matplotlib-inline, python3-meep, python3-meep-mpi-default, python3-meep-openmpi, python3-mockldap, python3-oslosphinx, python3-otf2, python3-pampy, python3-primecountpy, python3-pycallgraph, python3-pylint-common, python3-pynput, python3-pysolr, python3-qrencode, python3-qt5reactor, python3-rbd, python3-rediscluster, python3-requirement-parser, python3-ruamel.yaml.clib, python3-screed, python3-setuptools-gettext, python3-singledispatch, python3-social-django, python3-sorl-thumbnail, python3-soupsieve, python3-sphinxtesters, python3-srsly, python3-swagger-spec-validator, python3-tds, python3-traittypes, python3-unicorn, python3-uwsgidecorators, python3-wimsapi, python3-zeroc-ice, python3-zookeeper, slurm-client-emulator, slurmrestd, uwsgi-plugin-alarm-curl, uwsgi-plugin-alarm-xmpp, uwsgi-plugin-curl-cron, uwsgi-plugin-emperor-pg, uwsgi-plugin-rack-ruby3.1, uwsgi-plugin-router-access

**crash** (91): algotutor, alsa-oss, android-logtags-tools, apulse, auto-apt-proxy, avr-libc, cmtk, coco-java, command-not-found, compartment, dante-client, ddskk, debci, developers-reference, dgit-infrastructure, divxcomp, dmm-utils, duma, felix-main, fl-cow, fonty-rg, ftools-fv, hdf5-helpers, hollywood, indi-starbook-ten, indigo-utils, ipig, ipv6pref, janino, jenkins-debian-glue, jeuclid-cli, jeuclid-mathviewer, jgit-cli, junit, leaktracer, mangohud, mew-beta-bin, mew-bin, minlog, mono-gac, mpdtoys, netpipes, node-nunjucks, nyquist, osptoolkit, pcp-export-pcp2elasticsearch, pcp-export-pcp2graphite, pcp-export-pcp2influxdb, pcp-export-pcp2json, pcp-export-pcp2spark, pcp-export-pcp2xlsx, pcp-export-pcp2xml, pcp-export-pcp2zabbix, phyutility, pixelmed-webstart-apps, proxychains, python3-cpuinfo, python3-django-cacheops, python3-django-casclient, python3-django-graphene, python3-django-haystack, python3-django-haystack-redis, python3-django-imagekit, python3-django-ipware, python3-django-ldapdb, python3-django-libsass, python3-django-maintenance-mode, python3-django-parler, python3-django-pyscss, python3-django-tables2, python3-drmaa, python3-frozendict, python3-harp, python3-postgresfixture, python3-pyequihash, python3-pypass, python3-searx, python3-sphinx-qt-documentation, python3-stringtemplate3, python3-xapian-haystack, ruby-standalone, rust-web-gdb, slay, spview, squeak-vm, sysvinit-utils, tclcl, tmperamental, tomcat-jakartaee-migration, vim-runtime, visolate

**install-failed** (23): coreutils, crowdsec, debian-edu-router-config, dummydroid, eye, fp-compiler-3.2.2, fp-ide-3.2.2, im, lava-dispatcher-host, lcl-utils-2.2, lintian, maildrop, mrrescue, prelude-manager, prewikka, pv-grub-menu, slrnpull, spf-tools-python, ssmtp, stone, swi-prolog-core, telnetd-ssl, tin

**hang** (8): empire-hub, ngetty, openwince-jtag, osmo-bsc-meas-utils, python3-dmidecode, python3-preludedb, tetrinet-server, uim

## Rules added after the full run

The full run let apt remove packages while it installed (the console's helper never
does: it always runs apt with `--no-remove`), and it tested packages that are part
of the system image already. `tools/appstore/build_catalog.py` now also leaves out:

| Rule | Taken out of the 9,985 |
|---|---|
| already part of the system image (apt, bash, login, mount, util-linux ...) | 51 |
| brings a command that starts or switches off the system (halt, reboot, poweroff, shutdown, init, telinit) | 3 |
| can only be installed by removing a part of the system image (its Conflicts or Breaks, or an image package's, name it; versions are compared like dpkg does) | 2 |

- **already in the image (51):** adduser, apt, base-passwd, bash, bsdutils, busybox,
  ca-certificates, curl, dash, debconf, debianutils, diffutils, dpkg, dropbear-bin,
  e2fsprogs, evtest, fbset, findutils, gpgv, grep, gzip, hostname, htop,
  init-system-helpers, insserv, iproute2, iputils-ping, iw, less, login, logsave,
  makedev, mawk, mount, nano, ncurses-bin, openssl, passwd, perl-base, poppler-utils,
  python3, python3-minimal, python3.11, python3.11-minimal, sed, startpar,
  sysvinit-core, tar, usbutils, util-linux, wpasupplicant
- **starts or switches off the system (3):** finit-sysv, molly-guard, runit-init
- **would remove a part of the system (2):** busybox-static (conflicts with busybox),
  inetutils-ping (conflicts with ping, which iputils-ping provides)

The run's logs agree: busybox-static and inetutils-ping are the two packages whose
logs show dpkg removing a package (busybox and iputils-ping); runit-init's log shows it undoing
sysvinit-core's file diversions.

The size of each program now counts, like apt does, a choice ("a | b") as already
met when the image has one of the options. That made 1,462 sizes smaller and
brought 10 more packages under the 300 MB limit; those 10 have not been through the
emulator test, so they stay out until the next run (callaudiod, docker-clean,
emacs-nox, impressive-display, jupyter-notebook, laby, python3-neutron-lib,
python3-pulsectl, rtags, yotta). The next run also uses `--no-remove`.
Counts per rule: [filter-counts.txt](filter-counts.txt).
