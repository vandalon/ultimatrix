# Updates and releases

Updates are application images with signed manifests. The clock checks the signature and image, then normally refuses a superseded release.

The current stable release is **v0.11.0**. The latest published beta is **v0.12.0-beta.2**. The beta passed CI and still needs device checks for the 64×32 changes and sports auto-switching.

## Default: GitHub

- Push a tag (`git tag v0.3.0 && git push origin v0.3.0`). `.github/workflows/release.yml` builds all seventeen faces for both chips (ESP32 and ESP32-S3) and both panel sizes (64 rows and 32 rows, 68 images), signs the manifests and creates a GitHub release. It also publishes the browser flasher (`https://vandalon.github.io/ultimatrix/`) and a mirror of the update files (`/updates/`) to GitHub Pages.
- Stable releases go through a pull request: `dev` -> `main` (release notes as the description, auto-merge once checks pass). After the merge the tag is created on `main` and pushed by hand (a tag pushed by a workflow with `GITHUB_TOKEN` would not start the release workflow), then `dev` is fast-forwarded to `main`. Beta tags are cut on `dev` without a PR.
- Release notes: `firmware/tools/release-notes.py <tag>` builds them from the commit messages (`FEATURE:`/`BUG:`/... lines and their paragraphs) since the previous stable tag for a stable release, or the preceding tag of either channel for a beta. A stable tag puts them on its GitHub release; a beta tag creates a file-less pre-release with them. The settings page's update banner links its "What's new" to `https://github.com/vandalon/ultimatrix/releases/tag/<version>`.
- Clocks fetch `https://github.com/<repo>/releases/latest/download/<face>-manifest.json` (plus `.sig` and the image). An ESP32-S3 clock fetches `<face>-s3-manifest.json` (see [ESP32-S3](#esp32-s3)). A clock for the 64×32 panel (`UM_PANEL_ROWS=32`) adds `-r32` after that: `<face>-r32-manifest.json`, `<face>-s3-r32-manifest.json` (custom server folders are `<face>-r32/` and `<face>-s3-r32/`). Its signed manifest carries `"rows":32`; a manifest without `rows` is a 64-row image. A clock refuses a manifest whose `rows` is not its own panel height ("Update is for a different panel size"), so a 64×32 clock is never given a 64×64 image or the other way round. The repo is `kUpdateRepo` in `firmware/lib/core/UpdateTrust.h`.
- One-time setup (done): `kUpdateRepo` is `vandalon/ultimatrix`, Pages source is GitHub Actions, and the private key is stored:
  `gh secret set UPDATE_SIGNING_KEY < .tools/update-signing.pem`
- Clocks check once a day. With Automatic updates on (default, Settings > Advanced) a newer release is installed by itself; a failed install is retried once after a restart with no face loaded (update screen with progress bar).
- A manual run of the workflow (workflow_dispatch) builds without releasing.

## ESP32-S3

Each release has a second set of files for the ESP32-S3. They use the face name with `-s3` after it: `<face>-s3-manifest.json` on GitHub, and `<face>-s3/manifest.json` on the beta branch or a private server. The `mode` field in the manifest has the same suffix. The classic ESP32 names did not change, so clocks on earlier releases continue to update.

A clock asks only for the files of its own chip, and it refuses a manifest or an image for the other chip. The bridge image is for the classic ESP32 only.

A clock that runs an S3 build from before this channel cannot update itself. Flash it one time over USB with a release build from the [web flasher](https://vandalon.github.io/ultimatrix/) (untick "Erase" to keep the settings), or from source:

```sh
cd firmware
UM_TARGET=esp32s3 ./tools/idf.sh <face> -p PORT flash
```

## Beta channel

- Push a tag with `-beta` in it (`git tag v0.8.0-beta.1 && git push origin v0.8.0-beta.1`). The same workflow builds and signs all faces, creates a pre-release with notes, and publishes the [beta browser flasher](https://vandalon.github.io/ultimatrix/beta/) and API docs under `/beta/`. It force-pushes the signed files to the single-commit branch `beta` (`<face>/manifest.json`, `manifest.sig`, image), replacing the previous beta.
- Easiest: switch on Settings > Advanced > Firmware updates > Beta updates (it fills in the address below; switching off clears it). Or a clock joins the beta by entering `https://raw.githubusercontent.com/vandalon/ultimatrix/beta` as the update server (Settings > Advanced). Empty goes back to stable releases.
- The updater keeps separate install history for GitHub stable and custom servers. Beta uses the custom-server history. Clearing the beta source checks the stable channel again. If the stable release is older than the running firmware, see [Forcing a used or superseded release](#forcing-a-used-or-superseded-release). The beta source keeps offering the last published beta until it is replaced.

## Forcing a used or superseded release

If an install fails with "This update release has already been used or superseded.", the update banner in Settings shows a **Force update** button. It sends `POST /api/firmware?force=1` (the same `force` that also lets an update pause live sports data), which skips only that release-number check, so it can reinstall the same release or move to an older one. The signed manifest, face, size, SHA-256 checksums and image header are still verified, so an unsigned or altered image is refused. The recorded release number is never lowered. Preparing a face ahead of time always uses the release check. The 30-second gap between attempts still applies, as does the admin PIN if set. A forced older build still has to pass the boot health check or the clock rolls back.

## Private server (own hosting, testing)

Settings, Advanced, "Update server": a base URL such as `http://192.168.7.77/ultiMatrix` (http or https). Empty means GitHub. Serve `manifest.json`, `manifest.sig` and the image under `<base>/<face>[-s3][-r32]/`. Add `-s3` for ESP32-S3 and `-r32` for 64×32, in that order.

- Build the faces, [package and sign the images](#update-source), then serve the generated folders at the update server address.
- Self-hosters who build their own images must replace the public key in `UpdateTrust.h` with their own and sign with the matching private key.
- Install history for custom servers is separate from the history for GitHub stable. Custom URLs share the same history for a given face. The running firmware’s release floor also applies.

## Memory

A face's static RAM (`.data` + `.bss`) is reserved in every boot, including the update-only boot that never loads the face, and it comes straight out of the heap the download needs. Every build runs `firmware/tools/check-static-ram.py`. The default budget is 62 KB for classic ESP32, 70 KB for classic Pac-Man with Bluetooth, and 72 KB for ESP32-S3 (`ULTIMATRIX_STATIC_RAM_KB`). Large objects (feed tickers, snapshots, caches) are allocated on the heap when the face starts, as the Football and F1/MotoGP faces do. The update-only boot also skips telnet and mDNS.

## Updates and switching faces

The clock checks for updates at startup when its cached check is missing or more than 24 hours old, then about once a day while running. With Automatic updates on (the default, under Advanced), a newer version is installed by itself and the clock restarts; with it off, checking installs nothing. Available updates appear on the boot screen and settings page; with Automatic updates off, installation starts when you choose it.

**Count this clock** (Advanced, on by default): once a day the clock sends the project only its face and firmware version, so active clocks can be counted. No address or ID is stored; turn it off to send nothing.

**Advanced → Storage** shows how much of the clock's flash disk is free, how much the saved drawings use, and the cached data the faces keep (Football's files and the F1/MotoGP cache). **Clear cached data** removes it to free space; the faces rebuild what they need, and saved drawings are never removed.

In **Advanced**, use **Check for updates** or **Install update**. The **Faces** category installs another face using the same update system. A live match or session can block a manual install. Confirm through the settings page if you want to interrupt it. If an install fails, for example for lack of memory, the clock restarts once and installs again without loading a face, showing an update screen with a progress bar.

Images need a signed manifest and a matching checksum. The updater checks the running build’s release floor and the install history for that face and channel. If you need one anyway, the update banner shows a **Force update** button, which skips only that check; the signature and image are still verified. Boot rollback is enabled, with startup health checks before a new image is confirmed; failure recovery still needs device checks.

### Update source

You can enter your own base address in **Advanced → Update server**. It must serve `manifest.json`, `manifest.sig` and the image in a folder for each face, for example `<base>/football/`.

Leaving the field empty selects GitHub releases from `vandalon/ultimatrix`, configured in [UpdateTrust.h](../firmware/lib/core/UpdateTrust.h). For your own GitHub release repository, change `kUpdateRepo` and rebuild. The compiled public key must match the key used to sign your releases.

For your own builds, the packaging script uses Python's `cryptography` package and the private signing key at `.tools/update-signing.pem`. After building, run this from the repository root:

```sh
python3 firmware/tools/package-firmware.py
```

It writes the built faces and signed manifests to `dist/firmware/`, in the folder layout expected by a private server. Keep the signing key private. Self-hosted face installation has been confirmed on a device.

## Recovering the browser flasher

The [release workflow](../.github/workflows/release.yml) needs the `UPDATE_SIGNING_KEY` repository secret and GitHub Pages configured for Actions. It keeps the complete stable and beta website on `pages-stable`. Pages deployments run one at a time and verify the public 64×64 and 64×32 manifests after publishing. For the first stable release after adding beta to the snapshot, the job can recover the current beta flasher from that tag’s original build artifacts. If those artifacts have expired, use the next beta build to restore `/beta/` before retrying Pages.

To retry a deployment, open the relevant tagged run and rerun only its `pages` job. This uses the existing build artifacts and release files. There is no need to rerun signing or publish another release.

Older beta runs have a job named `beta-pages`. With the original build artifacts still retained, rerunning just that job combines the current stable snapshot on `pages-stable` with the beta flasher from that run. Use the run for the beta tag currently on the `beta` branch. After redeploying, check the [stable flasher](https://vandalon.github.io/ultimatrix/), the [update index](https://vandalon.github.io/ultimatrix/updates/), and one 64×32 flasher manifest on each channel.
