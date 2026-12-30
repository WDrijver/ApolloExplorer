# ApolloExplorer — project notes

This project is part of **Apollo Projects**: the central project
instructions (knowledge base first, lessons back to it, toolchain
ApolloCrossDev for 68k code, the test devices, work style) apply here.
This file holds only what is specific to ApolloExplorer.

Read at the start of every session: `ROADMAP.md` (status, open items,
decisions) and `MEMORY.md` (working facts). The code facts (layout,
build, protocol rules) are in `AGENTS.md`; the release notes are
`WhatsNew.txt`.

@AGENTS.md
@ApolloKnowledgeBase/AGENTS.md

## What this project is

File transfer and remote shell between a PC/Mac and an Amiga: the server
on the Amiga (`Amiga/`: ApolloExplorerSrv, ApolloExplorerTool) and the
clients on macOS, Linux and Windows (the Qt 6 GUI, `acp`, `ash`).
Originally by Ronny Beck (`ronybeck/ApolloExplorer`); this repository,
**WDrijver/ApolloExplorer** (public, a fork), is where development
happens now. Default branch `main`.

## Target (exception, see ROADMAP)

- The server targets ApolloOS R10, AmigaOS 3.9 and AmigaOS 3.2 on any V4
  model (AGENTS.md).
- The clients are host programs (C++/Qt 6 on macOS, Linux, Windows) and
  are outside the 68k toolchain rule.

## Rules

- **Version numbers:** check ApolloSoftware for what is already released
  before choosing one. The clients take it from `VERSION_*` in
  `protocolTypes.h`, the server from `Amiga/protocolTypes.h`; the build
  scripts and the windows read it there, so never type it anywhere else.
  Each release gets a section in `WhatsNew.txt`.
- **Server first.** A protocol change ships the server and the clients
  together, and `WhatsNew.txt` says the server must be updated first.
- **Network faults:** before blaming the server, check the V4's network
  driver and MTU (v4net.device 3.1+ reports MTU 1498; older drivers need
  `MTU=1498`), and whether another session rebooted the V4.
- **Testing:** `tests/aetest.py` drives the server on a V4 (smoke, all,
  churn, big transfers, concurrent clients). The OS of a test V4 is
  identified with `Version` and its stack files, never from the discovery
  name. Say which OS a change was tested on.
- **macOS packages:** `build_macos_client.sh` signs the app; it signs and
  notarizes the `.pkg` only when a Developer ID Installer identity exists
  (see MEMORY.md).
- **Public repository:** no lab addresses, tokens, team IDs or private
  tool names. Licence MIT; keep Ronny Beck's copyright.
