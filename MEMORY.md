# MEMORY.md: ApolloExplorer working facts

Facts that change; rules are in CLAUDE.md and AGENTS.md, plans in
ROADMAP.md. Started 2026-12-12 at the import into Apollo Projects, from
the repository and the old local Claude memory of `~/ApolloExplorer`
(three notes: release-number check, now a rule; macOS signing; the V4 MTU
root cause). Lab addresses from those notes are left out: this
repository is public, and the hub instructions hold the lab.

## State (2026-12-12)

- Latest version **1.4.5** (2026-11-25): the server no longer limits TCP
  segments to 1400 bytes; needs v4net.device 3.1 or `MTU=1498`.
  Full `tests/aetest.py` suite passed on an ApolloOS R9.9 V4 with
  v4net.device 3.1 (10 x 10 MB transfers, 6 concurrent clients, busy,
  idle, 20 runs each of ash/acp).
- Open PR #15 (AmanitaHouse): FreeArgs unreachable after ReadArgs.
- Remote branches: five merged PR branches are still on GitHub
  (`feature/macos-plist-version`, `fix/amigainfofile-warnings`,
  `fix/macos-plist-identifier-icon`, `fix/server-reliability`,
  `server/drop-tcp-maxseg`); `release-1.4.1` (merged) and
  `pr-7-release-packaging` (unmerged, 2026-09-26).
- The local clone `~/ApolloExplorer` on the MacMini is on
  `fix/pkg-no-relocation` with uncommitted changes (Amiga/
  AEDiscoveryThread.c and others): ask Willem before touching it.

## Speed (1.4.7, 2026-12-15)

- Measured with `tests/aebench.py` (protocol level) and acp/ash end to
  end, on DEV with AROSTCP and v4net.device 3.3. The stack ceilings
  there are about 8.7 MB/s send and 11.5 MB/s receive (V4 side), so
  downloads (8.5) are at the limit and uploads (11.7) nearly.
- Most of the old time went to fixed waits: Delay() polls in the
  server, 200-500 ms sleeps and 5-10 ms polls in acp/ash. Look for
  those first before touching the protocol.
- A 128 KB send buffer made downloads slower than 64 KB on AROSTCP.

## Status AppIcon (1.5.0, 2026-12-15)

- ApolloOS uses the AmigaOS 3.9 workbench.library (46.5, converted to
  68080 asm in ApolloOS-R10-Dev): an AppIcon whose DiskObject comes from
  NewDiskObject() + IconControl() is refused (DupDiskObject fails, error
  212); a DiskObject from GetDiskObject() of a GlowIcon file works. So the
  server writes its built-in .info files to T:, loads and deletes them.
- The AROS-style AppIcon render hook is not available; an icon only
  changes by RemoveAppIcon + AddAppIcon, and the label text is not copied.
- During a big transfer the client threads (pri 8) and the TCP stack (5)
  use the whole CPU, so the Workbench (1) cannot redraw. The sampling runs
  at pri 9 and a transfer thread sleeps one tick after each icon change.
  Client threads at pri 0-1 cost 15-20 % of the upload speed.
- The icons come from `Amiga/icons/mkstatusicons.py` (no extra Python
  modules): the ApolloExplorer icon of ApolloOS (`Amiga/icons/ApolloExplorer.info`,
  from ApolloOS-Binaries `Tools/`) plus a status badge; previews in
  `Amiga/icons/preview/`.
- Keep each image at 64 colours or fewer: the 3.9 Workbench maps an icon's
  palette to screen pens even on a 32-bit screen, and with the source
  icon's 176/228 colours the badge's colours came out as the nearest free
  pen (garbled). Check with a pixel-exact screenshot, not the capture card.

## MTU history (2026-11)

- The V4 could not send IP packets over 1498 bytes, so every server
  reply over ~1460 bytes (ash output, downloads, big listings) was lost.
  1.4.4 worked around it with TCP_MAXSEG 1400; the root cause was fixed
  in v4net.device 3.1 (V4Net PR #1), and 1.4.5 dropped the workaround.
- AmiTCP_NG on AmigaOS 3.9 has no TCP_MAXSEG: use `mtu=` in the
  interface file there with an older driver.
- Remote server restart through ash: `Run >NIL: Execute RAM:aerestart`
  (Wait 3, `ApolloExplorerTool KILL`, Wait 10, `Run >NIL:
  SYS:C/ApolloExplorerSrv`).

## macOS signing (as of 2026-11-15)

- Developer ID Application certificate in the login keychain (expires
  2027-02-01); notarytool keychain profile `AC_PASSWORD`; `APPLETEAMID`
  exported in `~/.zshrc`.
- No Developer ID Installer certificate yet (only the Account Holder can
  make it, on the developer website with a CSR). `.pkg` signing and
  notarization postponed by Willem. Check with
  `security find-identity -v | grep Installer`.
