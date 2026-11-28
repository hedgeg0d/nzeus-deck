# App Store: try it on the console

The App Store passes all its PC checks, but a PC is not the console. This list is
for trying it on a real console before you trust it. Write what happened next to
each step. If something goes wrong, note the step number and what the screen said.

You need: a console with NZEUS Deck on its card, a Wi-Fi dongle, a Wi-Fi network
with internet, and a PC for the logs (`collect-logs.bat`). Do the steps in order.
Use a card you don't mind wiping for steps 8 and 9.

1. **Start fresh.** Put a new Deck on the card (`install-new-card.bat`). Switch the
   console on and wait for Home.
2. **Connect Wi-Fi.** Open **Wi-Fi** and join your network. Check the Clock app
   shows the right date.
3. **First install, with a timer.** Home page 2 > **App Store** > **Games** >
   pick a small game (for example 2048) > **A = Install**. Start a stopwatch
   when you press A. The first install also downloads Debian's list of programs,
   so it takes about a minute longer than the next ones. Write the time.
   Meanwhile open **System health** from another tool if you can, and note the free
   memory.
4. **Open it.** When it says done, press **A = Open**. The program must fill the
   screen. Try the buttons: A = Enter, B = Esc, Y = Ctrl+C, the D-pad = arrows.
   Press **START** and choose **Close**. You must land back in the store.
5. **See the Home tile.** Go to Home page 2. The program must have its own tile.
   Open it from there.
6. **Try each Tested program.** Install and open every program marked Tested
   (the **Tested** shelf). For each one write: installs yes/no, opens yes/no,
   buttons work yes/no.
7. **Remove one.** Open an installed program > **Y = Remove**. Its tile must
   leave Home. Check the store now shows it as not installed.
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
11. **Clock set to 1970, once.** On a card that has never used Wi-Fi, the clock
    can start at 1970. Open the App Store and install something: it must still
    work (the store sets the clock first). Write what happened.
12. **Collect the logs.** Run `collect-logs.bat` on the PC and keep the folder with
    your notes.

When all steps pass, tell the programs you tried: add them to
`tools/appstore/tested.txt` (name, the command that opens it, a short description,
the date) and rebuild the list with `tools/appstore/build_catalog.py`. Then add the
results to [TEST-REPORT-2026-11.md](TEST-REPORT-2026-11.md).
