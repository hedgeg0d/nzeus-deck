#ifndef NZEUS_NZAPPS_H
#define NZEUS_NZAPPS_H

/* NZEUS apps: programs that are not in Debian, installed by the App Store from
 * a release their developer published. The contract for those developers:
 * docs/GAMES-APPS.md (design: docs/specs/2026-11-28-app-store-design.md, 13).
 * core/deck-modern/nzeus-apps.sh installs each one into a folder of its own,
 * with its description nzeus-app.txt (one key=value per line):
 *     name version title type run settings files system license
 * type: hub (the Games app), player (an emulator program), core (a part the
 * Games app loads), app (anything else; the default).
 * Games and BIOS files are never part of one: the user copies them in. */

typedef struct {
    char name[64], version[32], title[64], type[16], run[256], settings[128],
         files[128], system[16], license[64];
    char dir[320];               /* the folder it is installed in */
} NzAppInfo;

/* Where things live (the helper's copy is at the top of nzeus-apps.sh: change
 * both together). The NZ_* variables are for the PC tests. */
const char *nzapps_games_home(void);  /* NZ_GAMES_HOME, else NZ_DIR/games: the Games app, players */
const char *nzapps_cores_dir(void);   /* .../cores: cores */
const char *nzapps_saves_dir(void);   /* .../saves: saves, SAVES/SYSTEM */
const char *nzapps_roms_dir(void);    /* NZ_SD_GAMES (else /sdcard/nzeus/games) /roms: games, ROMS/SYSTEM */
const char *nzapps_bios_dir(void);    /* .../bios: BIOS files */
const char *nzapps_dir(void);         /* NZ_NZAPP_DIR, else /data/nzeus/nzapps: other apps */

/* An installed app's description (found in whichever folder it is in);
 * 0 = read (and it looks right), -1 = not installed / damaged */
int nzapps_read(const char *name, NzAppInfo *info);

/* Open an installed app. The Games app (hub) and apps start full screen
 * (hw_fullscreen_run); a player that opens files first lists the user's games
 * for its system (the "no games yet" message when there are none); a core is
 * opened from the Games app. */
void nzapps_open(const char *name);

/* The Games app: 1 while it is installed (with its description in *info, if
 * given). The Games tile (its Home tile) and the Settings "Emulators" page are
 * there only then, so a Deck without games stays clean. */
int nzapps_games_app(NzAppInfo *info);

/* Settings > Emulators > "Emulators app settings": the Games app full screen with its
 * own settings= options */
void nzapps_open_games_settings(void);

/* for tests: the games the list offered last time, and how many */
int nzapps_game_count(void);
const char *nzapps_game(int i);

#endif
