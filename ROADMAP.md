# ROADMAP.md: ApolloExplorer

The progress tracker for ApolloExplorer. Keep it current.

## Status

- Version 1.4.5 (2026-11-25). Joined Apollo Projects on 2026-12-12.

## Open items

- [ ] Review the 1.5.0 PR (live status AppIcon, on top of 1.4.7). Tested on
      DEV (ApolloOS R10 dev build with the 3.9 workbench.library 46.5): icon
      states and label during transfers (screen capture), status window and
      Stop server, aetest all, speed with and without the icon. Still to test:
      AmigaOS 3.9 and 3.2 (icon look, fallback image), and the error state
      (a disk that fills up during an upload).

- [ ] Review the 1.4.7 PR (faster transfers, server and clients). Tested
      on DEV (ApolloOS R10 dev build, AROSTCP and v4net.device 3.3):
      aetest all and clients pass; numbers in WhatsNew.txt. Still to test
      on AmigaOS 3.9 / 3.2 (other TCP stacks) and with the GUI by hand.

- [ ] Review the 1.4.6 PR: the OS line showed garbage on ApolloOS R9.9 / R10
      (no ENV:APOLLOVERSION, uninitialised buffer sent). Tested on DEV
      (R9.9-RC05): announces "ApolloOS R9.9-RC05", smoke 12/12 ok.

- [ ] Review PR #15 (FreeArgs after ReadArgs).
- [ ] Test 1.4.5 with v4net.device 3.1 on AmigaOS 3.9 and 3.2 (only
      ApolloOS R9.9 tested so far).
- [ ] Rare 1-1.5 s stalls when the V4 Ethernet loses a packet in
      back-to-back bursts (seen with 1.4.4): still there with 3.1?
- [ ] `.pkg` signing and notarization: needs the Developer ID Installer
      certificate (postponed).
- [ ] Clean up the merged remote branches (MEMORY.md); decide on
      `pr-7-release-packaging` and on the uncommitted
      `fix/pkg-no-relocation` work in `~/ApolloExplorer`.
- [ ] **Target exception (Willem):** proposed text for the hub
      instructions: "Exception, ApolloExplorer: the server targets
      ApolloOS R10, AmigaOS 3.9 and 3.2 on any V4; the PC clients (C++/Qt
      6 on macOS, Linux, Windows) are outside the 68k toolchain rule."

## Decisions

- 2026-11-16: no more MTU workarounds; fix the driver instead (done in
  v4net.device 3.1).
- 2026-11-25: 1.4.5 drops TCP_MAXSEG 1400.
- 2026-12-12: joined Apollo Projects; one main repo, no satellites.
