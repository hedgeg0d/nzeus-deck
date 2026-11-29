# App Store: try it on the console

The App Store passes all its PC checks, but a PC is not the console. This list is
for trying it on a real console before you trust it. Write what happened next to
each step. If something goes wrong, note the step number and what the screen said.

You need: a console with NZEUS Deck on its card, a Wi-Fi dongle, a Wi-Fi network
with internet, and a PC for the logs (`collect-logs.bat`). Do the steps in order.
Use a card you don't mind wiping for steps 8 and 9.

1. **Start fresh.** Put a new Deck on the card (`install-new-card.bat`). Switch the
   console on and wait for Home. (Until 10 programs are marked Tested, a release
   image is refused. Build the image for this test with `NZ_APPSTORE_UNTESTED=1`,
   for example `NZ_APPSTORE_UNTESTED=1 bash ports/r36s-hichip/rootfs/debian/build-debian.sh ...`.)
2. **Connect Wi-Fi.** Open **Wi-Fi** and join your network. A fresh card may show
   the date as 1970. That is expected: the App Store sets the clock on the first
   install (step 3).
3. **First install, with a timer.** Home page 2 > **App Store** > **Games** >
   pick a small game (for example 2048) > **A = Install** > answer the question
   (it shows the sizes). Start a stopwatch when you confirm. The first install
   also sets the clock and downloads Debian's list of programs, so it takes about a
   minute longer than the next ones. Write the time. When it is done, check the
   Clock app shows today's date. To note the free memory, close the store and
   open **System health**, or run `free -m` over SSH.
4. **Open it.** When it says done, press **A = Open**. The program must fill the
   screen. Try the buttons: A = Enter, B = Esc, Y = Ctrl+C, the D-pad = arrows.
   Press **START** and choose **Close**. You must land back in the store.
5. **See the Home tile.** Go to Home page 2. The program must have its own tile.
   Open it from there.
6. **Try the starter programs.** The **Tested** shelf only appears once programs
   are marked as tried in `tools/appstore/tested.txt`, so until then pick the
   starter programs yourself (for example 2048, btop, mc, nInvaders, tmux).
   Install and open at least 10. For each one write: installs yes/no, opens
   yes/no, buttons work yes/no. Also install one Python library (for example
   python3-serial). A library is not opened on its own: open the **Python** app
   and type `import serial`. Write whether the import works.
7. **Remove one.** Open an installed program > **Y = Remove**. The question must
   say what else goes with it, if anything. Its tile must leave Home. Check the
   store now shows it as not installed.
8. **Pull the Wi-Fi dongle during a download.** Start installing a bigger program
   (for example git or vim). When the progress bar moves, unplug the dongle. You
   must get a plain message, not a frozen screen. Plug it back in and install
   again: it must work.
9. **Fill the card on purpose.** Install programs until the card is nearly full
   (or copy big files in over USB). The store must say there is not enough space
   *before* it starts, and nothing may break.
10. **Pull the power during an install.** Start an install, wait for the progress
    bar to move, and hold the power button until the console switches off. Switch
    it on again and open the App Store. It must offer **Repair**. Run it. Then
    install the same program again: it must work.
11. **Run install.bat again.** With a few programs installed (and Retro Games,
    if you have it), put the card in the PC and run `install.bat` again. Start
    the console, connect Wi-Fi and open the App Store. It must ask **Install your
    N programs again?** and name the Debian programs (not Retro Games: it is kept).
    Press **B**: the list. Close and open the store: it asks again. Press **A**:
    they install one after the other and their Home tiles come back. Your games,
    saves and settings must still be there.
12. **Collect the logs.** Run `collect-logs.bat` on the PC and keep the folder with
    your notes.

When all steps pass, tell the programs you tried: add them to
`tools/appstore/tested.txt` (name, the command that opens it, a short description,
the date) and rebuild the list with `tools/appstore/build_catalog.py`. Then add the
results to [TEST-REPORT-2026-11.md](TEST-REPORT-2026-11.md).
