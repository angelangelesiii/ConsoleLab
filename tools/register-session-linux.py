#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Register the ConsoleLab launcher and .clsession type for the current Linux user."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys


HERE = Path(__file__).resolve().parent
APP_ID = "org.consolelab.ConsoleLab"
MIME = "application/x-consolelab-session"


def desktop_exec(executable):
    # Escape the desktop entry value after quoting its executable argument.
    path = str(executable).replace("%", "%%")
    quoted = "".join("\\" + char if char in '\\"$`' else char for char in path)
    escaped = quoted.replace("\\", "\\\\").replace("\t", "\\t").replace("\n", "\\n").replace("\r", "\\r")
    return f'"{escaped}" %f'


def register(executable, data_home):
    mime = data_home / "mime"
    applications = data_home / "applications"
    desktop_id = f"{APP_ID}.desktop"
    icon_root = data_home / "icons" / "hicolor" / "scalable"
    for folder in (mime / "packages", applications, icon_root / "apps", icon_root / "mimetypes"):
        folder.mkdir(parents=True, exist_ok=True)
    icon = HERE.parent / "studio" / "consolelab.svg"
    shutil.copyfile(icon, icon_root / "apps" / f"{APP_ID}.svg")
    shutil.copyfile(icon, icon_root / "mimetypes" / f"{MIME.replace('/', '-')}.svg")
    (mime / "packages" / f"{APP_ID}.xml").write_text(f"""<?xml version="1.0" encoding="UTF-8"?>
<mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info">
  <mime-type type="{MIME}">
    <comment>ConsoleLab Session</comment>
    <sub-class-of type="application/json"/>
    <glob pattern="*.clsession"/>
  </mime-type>
</mime-info>
""", encoding="utf-8")
    (applications / desktop_id).write_text(f"""[Desktop Entry]
Type=Application
Name=ConsoleLab
Exec={desktop_exec(executable)}
Icon={APP_ID}
MimeType={MIME};
Categories=AudioVideo;Audio;
Terminal=false
""", encoding="utf-8")

    subprocess.run(["update-mime-database", str(mime)], check=True)
    subprocess.run(["update-desktop-database", str(applications)], check=True)
    current_default = subprocess.run(["xdg-mime", "query", "default", MIME],
                                     check=True, capture_output=True, text=True).stdout.strip()
    if not current_default:
        subprocess.run(["xdg-mime", "default", desktop_id, MIME], check=True)
    elif current_default != desktop_id:
        print(f"ConsoleLab is available via Open With. The current default is {current_default}.")
        return
    print(f"Registered .clsession files with {executable}.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", nargs="?", type=Path, default=HERE.parent / "build" / "ConsoleLab")
    args = parser.parse_args()
    if sys.platform != "linux":
        parser.error("Run this script in the Linux desktop session.")
    executable = args.executable.expanduser().resolve()
    if not executable.is_file() or not os.access(executable, os.X_OK):
        parser.error(f"Pass the path to the built ConsoleLab executable: {executable}")
    if "=" in str(executable):
        parser.error("A desktop launcher cannot use an executable path containing '='.")
    tools = ("update-mime-database", "update-desktop-database", "xdg-mime")
    missing = [tool for tool in tools if not shutil.which(tool)]
    if missing:
        parser.error(f"Missing desktop registration tools: {', '.join(missing)}")
    data_home = Path(os.environ.get("XDG_DATA_HOME", ""))
    if not data_home.is_absolute():
        data_home = Path.home() / ".local" / "share"
    try:
        register(executable, data_home)
    except (OSError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"ConsoleLab session registration failed: {error}\n")


if __name__ == "__main__":
    main()
