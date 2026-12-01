#!/usr/bin/env python3
"""Check Xcode project metadata, shipped assets, and Swift syntax on any host."""

import json
import plistlib
import struct
import xml.etree.ElementTree as ET
from pathlib import Path

from openstep_parser import OpenStepDecoder
from tree_sitter import Language, Parser
import tree_sitter_swift


ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "DumplingGo"
PROJECT = ROOT / "DumplingGo.xcodeproj"
BUNDLE_ID = "com.alvinedgecloud.dumplinggo"


def check(condition, detail):
    if not condition:
        raise SystemExit(detail)


def read_project():
    project = OpenStepDecoder.ParseFromString((PROJECT / "project.pbxproj").read_text(encoding="utf-8"))
    objects = project["objects"]
    (target_id,) = objects[project["rootObject"]]["targets"]
    target = objects[target_id]
    check(target["productType"] == "com.apple.product-type.application", "Missing iOS app target")

    sources = set()
    resources = set()
    for phase_id in target["buildPhases"]:
        phase = objects[phase_id]
        for item in phase["files"]:
            path = APP / objects[objects[item]["fileRef"]]["path"]
            check(path.exists(), f"Missing Xcode target entry: {path.name}")
            if phase["isa"] == "PBXSourcesBuildPhase":
                sources.add(path)
            elif phase["isa"] == "PBXResourcesBuildPhase":
                resources.add(path)
    check(sources == set(APP.rglob("*.swift")), "Swift files and Compile Sources differ")
    privacy = APP / "PrivacyInfo.xcprivacy"
    check(privacy in resources, "Privacy manifest is missing from the app bundle resources")
    with privacy.open("rb") as file:
        manifest = plistlib.load(file)
    check(any(
        item["NSPrivacyAccessedAPIType"] == "NSPrivacyAccessedAPICategorySystemBootTime"
        and "35F9.1" in item["NSPrivacyAccessedAPITypeReasons"]
        for item in manifest["NSPrivacyAccessedAPITypes"]
    ), "Missing BLE timer reason in privacy manifest")

    for configuration in objects[target["buildConfigurationList"]]["buildConfigurations"]:
        settings = objects[configuration]["buildSettings"]
        check(settings["PRODUCT_BUNDLE_IDENTIFIER"] == BUNDLE_ID, "Bundle ID changed")
        check(settings["INFOPLIST_KEY_CFBundleDisplayName"] == "饺子游", "Incorrect app display name")
        for permission in ("NSBluetoothAlwaysUsageDescription", "NSSpeechRecognitionUsageDescription"):
            check(bool(settings.get(f"INFOPLIST_KEY_{permission}")), f"Missing permission description: {permission}")

    scheme = ET.parse(PROJECT / "xcshareddata" / "xcschemes" / "DumplingGo.xcscheme")
    references = list(scheme.iter("BuildableReference"))
    check(bool(references), "Shared scheme has no buildable targets")
    for reference in references:
        check(reference.attrib["BlueprintIdentifier"] == target_id, "Shared scheme target changed")
        check(reference.attrib["BuildableName"] == "DumplingGo.app", "Unexpected scheme product")
    return sources


def check_assets():
    for manifest in (APP / "Assets.xcassets").rglob("*.json"):
        asset = json.loads(manifest.read_text(encoding="utf-8"))
        for image in asset.get("images", []):
            path = manifest.parent / image["filename"]
            with path.open("rb") as file:
                header = file.read(26)
            check(header[:16] == b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR", f"Invalid PNG: {path.name}")
            width, height, depth, color = struct.unpack(">IIBB", header[16:])
            expected = (1024, 1024, 8, 2) if manifest.parent.name == "AppIcon.appiconset" else (512, 512, 8, 6)
            check((width, height, depth, color) == expected, f"Invalid dimensions or color mode: {path.name}")


def main():
    sources = read_project()
    check_assets()
    parser = Parser(Language(tree_sitter_swift.language()))
    for source in sorted(sources):
        check(not parser.parse(source.read_bytes()).root_node.has_error, f"Swift syntax error: {source.name}")
    print(f"Verified Xcode project, shared scheme, assets, and {len(sources)} Swift syntax trees.")


if __name__ == "__main__":
    main()
