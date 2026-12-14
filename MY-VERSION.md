# About this version of GTA6 Custom Radio

This is a copy (a "fork") of [kunaiss/GTA-6-Custom-Radio-Station](https://github.com/kunaiss/GTA-6-Custom-Radio-Station)
with fixes that make Spotify more reliable, and local radio stations. Everything else works exactly like the original.

## What's different

- **Less stutter while driving.** Spotify has a bigger safety buffer (1.5 s instead of 0.8 s), and the part
  that records Spotify gets top audio priority, so a busy game can't starve it.
- **Short game freezes no longer pause Spotify.** Before, a 0.3 s hitch (common when getting into a car)
  paused Spotify and started it again. Now that takes 2 s.
- **Spotify starts when you get in a car.** The mod keeps pressing play for up to 6 seconds until Spotify
  really plays, instead of trying once.
- **Spotify never stays silent.** If the game closed before it could turn Spotify's own volume back up,
  Spotify was silent everywhere. The mod now repairs that on the next start.
- **Local radio.** Real radio stations as Custom sources: type your city in **Sources → Your city**, open
  **Local Radio**, choose **Find stations near** your city, and turn on the ones you want. See the README.
- The only side effect: Spotify reaches the car speakers about 0.7 s later than before.

## Install or update the mod in your game

1. Close the game.
2. Go to **https://github.com/dedmuus/GTA-6-Custom-Radio-Station/releases/latest** and download
   **GTA6-Custom-Radio.zip**. Use the ZIP, not the separate `.cmd` file: the separate one downloads the
   original mod instead of yours.
3. Right-click the ZIP, **Extract All...**, and extract it somewhere outside your game folder (Downloads is fine).
4. Open the extracted folder and double-click **Install-GTA6-Custom-Radio.cmd**.
5. Choose **[1] Install / Update** and pick your game's runner folder, same as when you first installed
   the mod. At the VISE question choose **2** to keep the VISE you already have.
6. Start the game. Your music, settings and logo stay as they were.

## Get updates from the original mod

When kunaiss releases a new version:

1. Go to **https://github.com/dedmuus/GTA-6-Custom-Radio-Station** (signed in as the owner of this fork).
2. Click **Sync fork**, then **Update branch**.
   - If GitHub says there's a conflict, don't discard anything. Get help merging the update.
3. GitHub rebuilds the mod by itself (about 15 minutes, watch the **Actions** tab).
4. A new release only appears when the version number changed. Then follow "Install or update" above.
   If the version number didn't change, open the **Actions** tab, click the newest green **build** run, and
   download **GTA6-Custom-Radio** under **Artifacts** instead (it's the same ZIP, zipped once more).

## If something's wrong

Your radio folder has `radio.log`. Lines starting with `spotify:`, `media:` and `game-sound:` show what
Spotify did, and `custom-radio:` lines show the local radio stations. Keep that file with a note of what
happened and roughly when, so it can be looked at.
