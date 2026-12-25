# Windows Portable Releases in FlameRobin

Starting with version 26.6.8, FlameRobin automatically builds and packages **Portable Release ZIP files** for Windows (both 32-bit and 64-bit architectures) via GitHub Actions.

These portable packages allow you to run FlameRobin on any Windows machine without requiring an installation process or pre-installing a Firebird server/client instance.

---

## 1. What's Inside the Portable ZIP

Each portable ZIP file contains a complete, self-contained environment:

- **FlameRobin Executable**: `flamerobin.exe` (built in Release mode).
- **FlameRobin Resources**: Complete subdirectories for configuration templates, documentation, styles, and templates:
  - `docs/`
  - `conf-defs/`
  - `code-templates/`
  - `html-templates/`
  - `sys-templates/`
  - `xml-styles/`
- **Firebird Client Library**: `fbclient.dll` and its helper `ib_util.dll` (matching the Firebird version specified in `vcpkg.json`, currently `5.0.4`).
- **Unicode Support (ICU)**: Required ICU libraries (e.g., `icu*.dll` and `icu*.dat`) needed by the Firebird client to handle international character sets.
- **Authentication Plugins**:
  - `plugins/srp.dll` (Secure Remote Password authentication plugin).
  - `plugins/legacy_auth.dll` and `plugins/legacy_usermanager.dll` (for legacy authentication support).
- **International Character Sets**:
  - `intl/fbintl.dll` and `intl/fbintl.conf` (for local character set translations).
- **Default Configuration**: A pre-configured `firebird.conf` file.

---

## 2. Advantages of the Portable Release

1. **Zero Installation**: Extract the ZIP to any folder (even a USB flash drive or a temporary directory) and run `flamerobin.exe` directly.
2. **Built-in Firebird Client**: You don't need to manually install Firebird or copy `fbclient.dll` to your system directories. The bundled `fbclient.dll` in the application directory is automatically loaded by FlameRobin.
3. **Out-of-the-box Embedded Support**: Because a default `firebird.conf` and all necessary authentication/unicode plugins are bundled next to `fbclient.dll`, you can connect to local `.fdb` databases in **Embedded Mode** immediately without setting up a remote server (see [Using Firebird Embedded](firebird_embedded.md) guide).

---

## 3. Where Settings are Stored

If there is a writable folder `data` next to `flamerobin.exe`, FlameRobin keeps its settings there: preferences, registered databases, statement history, and custom templates and styles. The portable ZIP contains this folder. Without it, FlameRobin uses `%LOCALAPPDATA%\flamerobin`.

- **Existing settings**: If the `data` folder has no settings yet, but there are settings in `%LOCALAPPDATA%\flamerobin`, FlameRobin offers to copy them when it starts. The original files are kept.
- **Updating**: Extract the new version to a new folder and copy the contents of the old `data` folder to the new one.
- **Other locations**: The command line option `-uh` and the environment variable `FR_USER_HOME` still take priority over the `data` folder.
- **Passwords**: Passwords stored in the Windows Credential Manager stay on the computer. Passwords saved in `fr_databases.conf` move with the `data` folder, so on a USB drive it is safer to use encrypted passwords or to always enter the password.
- **Crash reports**: Crash dumps are written to the folder `crashes` inside of the `data` folder, also if `-uh` or `FR_USER_HOME` is used.
- **WebView2**: The component that shows the property pages keeps its cache in the folder `webview2` inside of the `data` folder, also if `-uh` or `FR_USER_HOME` is used. If FlameRobin is closed, this folder can be deleted, and you don't have to copy it when you update. The environment variable `WEBVIEW2_USER_DATA_FOLDER` takes priority. Earlier versions left the cache in `%LOCALAPPDATA%\flamerobin\EBWebView`, which can be deleted if no installed FlameRobin uses it.
- **Still outside of the `data` folder**: Temporary files are written to the temporary folder of Windows.

### Linux

This also works on Linux, if there is a writable folder `data` next to the `flamerobin` executable. The packages don't contain this folder, so FlameRobin uses `~/.flamerobin` by default. For the `.tar.gz` package, create it in the `bin` folder of the extracted files:

```sh
mkdir flamerobin-<version>-linux-x64/bin/data
```

Only do this if you run FlameRobin in place. `install.sh` and `uninstall.sh` delete the whole installation folder when they replace or remove an installation, including a `data` folder in it.

macOS is not supported, because the executable is inside of the app bundle.

---

## 4. How it is Built

The portable releases are automatically compiled and packaged by GitHub Actions workflows:
- **PR/Branch builds** ([windows-build.yml](file:///.github/workflows/windows-build.yml)): Uploads the portable ZIP as a standard workflow run artifact (separate from the installer artifact).
- **Release builds** ([release.yml](file:///.github/workflows/release.yml)): Automatically compiles and publishes the portable ZIP files as release assets alongside the Inno Setup installers on the GitHub Release page (e.g. `flamerobin-portable-26.6.8-x64.zip` and `flamerobin-portable-26.6.8-x86.zip`).
