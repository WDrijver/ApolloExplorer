# ApolloExplorer Packaging

Scripts and metadata to build all three PC-side ApolloExplorer programmes —
the `ApolloExplorer` GUI client, the `acp` command-line copy tool, and the
`ash` command-line remote shell — into a single, native, installable package
per platform:

| Platform | Distro/Version   | Format | Script                        |
|----------|------------------|--------|--------------------------------|
| Linux    | Ubuntu (Debian)  | .deb   | `linux/build-deb.sh`          |
| Linux    | Fedora           | .rpm   | `linux/build-rpm.sh`          |
| macOS    | 13+ (Intel/ARM)  | .pkg   | `macos/build-pkg.sh`          |
| Windows  | Windows 11       | .msi   | `windows/build-msi.ps1`       |

Every package installs `acp` and `ash` onto the system `PATH`, so both are
runnable from any terminal/command prompt immediately after installing:

- **Ubuntu/Fedora**: installed to `/usr/bin`, already on `PATH`.
- **macOS**: inside the app, with links in `/usr/local/bin`, already on `PATH`.
- **Windows**: installed alongside `ApolloExplorer.exe` under
  `Program Files\ApolloExplorer`, which the MSI adds to the machine `PATH`
  (a new shell is required to pick it up; no reboot needed).

Each script builds the project from source and produces a package under that
platform's `dist/` folder. They are independent of, and complement, the
existing `build_linux_client.sh` / `build_macos_client.sh` /
`build_windows_client.ps1` scripts at the repository root, which produce
loose (unpackaged) build folders. On macOS the script at the root does it all.

## Linux

### Ubuntu / Debian (.deb)

```
packaging/linux/build-deb.sh [version]
```

Installs `build-essential` and the Qt6 dev packages if `qmake6` isn't found,
builds with qmake6/make, then stages and packages a `.deb` with `dpkg-deb`
into `packaging/linux/dist/`. Installs `ApolloExplorer`, `acp` and `ash` to
`/usr/bin`, with a desktop entry and icon under `/usr/share`.

Install the result with:

```
sudo apt install packaging/linux/dist/apolloexplorer_<version>_<arch>.deb
```

### Fedora (.rpm)

```
packaging/linux/build-rpm.sh [version]
```

Archives the current git `HEAD` (commit local changes first), builds it with
`rpmbuild` using `apolloexplorer.spec`, and drops the resulting `.rpm` into
`packaging/linux/dist/`.

Install the result with:

```
sudo dnf install packaging/linux/dist/apolloexplorer-<version>-1.*.rpm
```

## macOS (.pkg and .dmg)

| Script | What it does |
|---|---|
| `build_macos_client.sh` (root) | builds everything and runs the next two; needs Qt 6 |
| `macos/bundle.sh <folder>` | makes the complete `ApolloExplorer.app` from a finished build |
| `macos/build-pkg.sh <app>` | makes the installer from that app |
| `macos/release.sh <app or zip>` | signs and notarizes the app, and makes the `.pkg` and `.dmg` of a release |

`acp` and `ash` are inside the app (`Contents/MacOS`) and use its Qt, so nobody
has to install Qt. The installer puts the app in `/Applications` and links to
both in `/usr/local/bin`. With the `.dmg` the user drags the app over and has
no links; `acp` is then `/Applications/ApolloExplorer.app/Contents/MacOS/acp`.

`release.sh` needs `APPLETEAMID`, a "Developer ID Application" and a "Developer
ID Installer" certificate, and a notarytool profile; see the top of the script.

## Windows 11 (.msi)

```
powershell -ExecutionPolicy Bypass -File packaging\windows\build-msi.ps1 -Version 1.4.0
```

Requires the same Qt6/MinGW setup as `build_windows_client.ps1`, plus the
[WiX Toolset](https://wixtoolset.org/) CLI (`dotnet tool install --global
wix`, which requires the .NET SDK). Builds the app, `acp` and `ash`, stages
them with `windeployqt`, then packages the folder with WiX
(`ApolloExplorer.wxs`) into `packaging/windows/dist/ApolloExplorer-<version>.msi`.
Installs to `Program Files\ApolloExplorer` with a Start Menu shortcut for the
GUI app, and adds the install folder to the machine `PATH` so `acp.exe` and
`ash.exe` are runnable from any command prompt or PowerShell session.

## Builds on GitHub

`.github/workflows/clients.yml` runs these scripts on every pull request, by
hand (Actions, "PC clients", Run workflow) and on a version tag. It installs
and starts each package on a clean system and runs `tests/acptest.py` against
the mock server. The packages are the artifacts of the run.

Releasing:

1. Put the matching Amiga server in ApolloSoftware first.
2. Set `VERSION_*` in `protocolTypes.h`, add the section in `WhatsNew.txt`,
   merge, and push the tag (`1.5.3` or `1.5.3-beta`).
3. GitHub makes a **draft** release with the `.deb`, `.rpm` and `.msi`.
4. Download the artifact `macos-app` of the same run on a Mac with the
   certificates and run `packaging/macos/release.sh` on its zip. Add the `.pkg`
   and `.dmg` to the draft, complete the notes, and publish.

## Versioning

Each script takes the version as an optional argument/parameter. When
omitted, the version is extracted automatically from `VERSION_STRING` in
`protocolTypes.h` at the repository root, so packages stay in sync with the
protocol version by default. Pass a version explicitly to override this,
e.g. `packaging/linux/build-deb.sh 1.5.0`.
