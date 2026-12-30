# Putting RESON8 on GitHub and The FM-1 Firmware Hub

A checklist for the maker. The hub's own rules are at https://thefirmwarehub.com/submit/.

## 1. The repository

1. Create a public repository on GitHub, for example `reson8`. Description: "RESON8: a hybrid 8-track drum and synth computer for the M-VAVE FM-1".
2. Upload everything in this folder (`fmhub.json` must be in the root), and commit.

## 2. Build the firmware

Double-click `BUILD FIRMWARE (Windows).bat`. The build log should show the identity `FM-1_65810002` and end with `Firmware: output/reson8-fm1-v1.0.2.fwsc`.

## 3. Test on a real FM-1 (the hub lists only tested firmwares)

- Install it from M-VAVE's V15.
- Install it from another firmware.
- Leave it again: install another firmware and check that it comes back.
- Check the USB name (FM-1 RESON8) and that projects save after a power-off.

## 4. The release

1. On GitHub: Releases, Draft a new release, tag `v1.0.2`, title `RESON8 1.0.2`, paste the 1.0.2 part of CHANGELOG.md.
2. Attach the `.fwsc`. Name it `reson8.fwsc` and keep that same name for every later release, so players' Install button updates in place. (The identity also carries the version: 1.0.2 is FM-1_65810002.)
3. Publish.

## 5. The hub

1. Before sending, check the identity with the hub's "Is my identity free?" tool: `FM-1_65810002` (RESON8 uses the FM-1_658 start for all its versions: 658, then the major version as one digit, then minor and patch as two digits each).
2. Fill in the "Send it" form at https://thefirmwarehub.com/submit/: device FM-1, open source, the repository URL, firmware name RESON8, your name, a contact address, and a short description of your tests. Sounds: none (all synthesized; the default patches are your own).
3. Open the confirmation link in the hub's email.
4. Add the code from that mail to `fmhub.json` as `"verify": "hub-XXXXXXXX"`, commit and push. The hub reads `fmhub.json` every three hours.

## Later releases

Raise the version in `reson8-files/VERSION`, build, tag a new release and attach the new `reson8.fwsc`. The hub picks new releases up within three hours. Re-sending the form for the same repository updates the listing.
