# ROADMAP.md: ApolloExplorer

The progress tracker for ApolloExplorer. Keep it current.

## Status

- Server 1.5.4 (in work): started from its icon or the dock of ApolloOS R10,
  status window on a second start, a hint when no client is found.
- Version 1.5.3 (2027-01-01, beta, PC and Mac programs): a Mac installer with
  `acp` and `ash` inside the app.
- Version 1.5.2 (2027-01-01, beta, PC and Mac programs): the About and What's New
  windows showed 1.4. The server stays at 1.5.1 (`Amiga/protocolTypes.h`).
- Version 1.5.1 (2026-12-30, beta): delete and listing faults in the
  server, clients that hung or reported success (see `WhatsNew.txt`).
  Tested on ApolloOS R10 (AROSTCP) and against `tests/mockserver.py`.
- Version 1.5.0 (2026-12-15): live status AppIcon (PR 19), on top of
  1.4.7 faster transfers (PR 18) and 1.4.6 OS name fix (PR 17), all merged.
  Joined Apollo Projects on 2026-12-12.

## Open items

- [ ] Test 1.5.1 on AmigaOS 3.2 (delete, odd names, a drawer with 3000
      files), and the app by hand.
- [ ] A cancelled or broken upload leaves the part that arrived on the
      Amiga, under the full name. Delete it, or keep it?
- [ ] A rename that fails is not reported: the protocol has no answer to it.

- [ ] Test 1.4.6-1.5.0 on AmigaOS 3.9 and 3.2 (other TCP stacks): speed,
      the status icon's look (and the planar fallback on a Workbench without
      GlowIcons), and with the GUI by hand. So far tested on DEV only
      (ApolloOS R10 dev build, AROSTCP, v4net.device 3.3).
- [ ] Test the status icon's error state (a disk that fills up during an
      upload).
- [ ] Release 1.5.0: ApolloSoftware-AVL `Tools/ApolloExplorer/1.5.0-beta`
      (ApolloTeam-dev/ApolloSoftware-AVL PR 24), the ship-list pin in
      ApolloOS-R10-Dev (PR 78) and the dev collect in ApolloOS-Binaries
      (PR 15). DEV runs 1.5.0 from SYS:C (old server kept as
      SYS:C/ApolloExplorerSrv.1-4-x).

- [ ] Review PR #15 (FreeArgs after ReadArgs).
- [ ] Test 1.4.5 with v4net.device 3.1 on AmigaOS 3.9 and 3.2 (only
      ApolloOS R9.9 tested so far).
- [ ] Rare 1-1.5 s stalls when the V4 Ethernet loses a packet in
      back-to-back bursts (seen with 1.4.4): still there with 3.1?
- [ ] `.pkg` signing and notarization: needs the Developer ID Installer
      certificate; then run `packaging/macos/release.sh`.
- [ ] Clean up the merged remote branches (MEMORY.md); decide on
      `pr-7-release-packaging` and on the uncommitted
      `fix/pkg-no-relocation` work in `~/ApolloExplorer`.
- [ ] **Target exception (Willem):** proposed text for the hub
      instructions: "Exception, ApolloExplorer: the server targets
      ApolloOS R10, AmigaOS 3.9 and 3.2 on any V4; the PC clients (C++/Qt
      6 on macOS, Linux, Windows) are outside the 68k toolchain rule."

- [ ] Sign the Windows package, and sign and notarize the Mac package on
      GitHub (needs certificates as repository secrets).

## Decisions

- 2026-11-16: no more MTU workarounds; fix the driver instead (done in
  v4net.device 3.1).
- 2026-11-25: 1.4.5 drops TCP_MAXSEG 1400.
- 2026-12-12: joined Apollo Projects; one main repo, no satellites.
- 2027-01-01: the PC client packages live on the GitHub Releases page of this
  repository, built by GitHub from one version tag (packaging/README.md). The
  Amiga server stays in ApolloSoftware.
