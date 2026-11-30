#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0

"""Collect license files for the ESP-IDF components used in a firmware build."""

import argparse
import json
import shutil
from pathlib import Path


NOTICE_PREFIXES = ("LICENSE", "LICENCE", "COPYING", "NOTICE")


def copy_notice(source: Path, destination: Path) -> None:
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, destination)


def collect(description_path: Path, output: Path) -> int:
    description = json.loads(description_path.read_text(encoding="utf-8"))
    idf_path = Path(description["idf_path"]).resolve()
    project_path = Path(description["project_path"]).resolve()
    roots = {
        idf_path / "components": output / "esp-idf" / "components",
        project_path / "managed_components": output / "managed-components",
    }
    copy_notice(idf_path / "LICENSE", output / "esp-idf" / "LICENSE")
    copied = 1

    for path in sorted(set(description["build_component_paths"])):
        component = Path(path).resolve()
        for root, destination in roots.items():
            if component == root or not component.is_relative_to(root):
                continue
            for source in sorted(component.rglob("*")):
                if source.is_symlink() or not source.name.upper().startswith(NOTICE_PREFIXES):
                    continue
                if source.is_file():
                    copy_notice(source, destination / source.relative_to(root))
                    copied += 1
            break
    return copied


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("project_description", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    count = collect(args.project_description, args.output)
    print(f"Collected {count} third-party license and notice files.")


if __name__ == "__main__":
    main()
