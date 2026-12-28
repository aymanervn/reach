import argparse
import json
import xml.etree.ElementTree as ET
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--package", required=True)
    parser.add_argument("--manifest", required=True)
    parser.add_argument("--out-cpp", required=True)
    parser.add_argument("--out-h", required=True)
    args = parser.parse_args()

    package = Path(args.package).read_bytes()
    root = ET.parse(args.manifest).getroot()
    identity = None
    for child in root:
        if child.tag.rsplit("}", 1)[-1] == "Identity":
            identity = child
            break
    if identity is None:
        raise SystemExit("identity manifest has no Identity element")
    name = identity.attrib["Name"]
    publisher = identity.attrib["Publisher"]
    version_text = identity.attrib["Version"]
    version_parts = [int(part) for part in version_text.split(".")]
    if len(version_parts) != 4:
        raise SystemExit("identity package version must have four components")

    header = f"""#ifndef REACH_GENERATED_IDENTITY_PACKAGE_H
#define REACH_GENERATED_IDENTITY_PACKAGE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C"
{{
#endif

    extern const unsigned char reach_identity_package_bytes[];
    extern const size_t reach_identity_package_size;
    extern const char reach_identity_package_name[];
    extern const char reach_identity_package_publisher[];
    extern const unsigned short reach_identity_package_version_major;
    extern const unsigned short reach_identity_package_version_minor;
    extern const unsigned short reach_identity_package_version_build;
    extern const unsigned short reach_identity_package_version_revision;

#ifdef __cplusplus
}}
#endif

#endif
"""

    byte_rows = []
    for offset in range(0, len(package), 20):
        byte_rows.append(
            "    " + ", ".join(f"0x{value:02X}" for value in package[offset : offset + 20]) + ","
        )
    source = f"""#include "reach_identity_package.h"

const unsigned char reach_identity_package_bytes[] = {{
{chr(10).join(byte_rows)}
}};

const size_t reach_identity_package_size = {len(package)};

const char reach_identity_package_name[] = {json.dumps(name)};

const char reach_identity_package_publisher[] = {json.dumps(publisher)};

const unsigned short reach_identity_package_version_major = {version_parts[0]};

const unsigned short reach_identity_package_version_minor = {version_parts[1]};

const unsigned short reach_identity_package_version_build = {version_parts[2]};

const unsigned short reach_identity_package_version_revision = {version_parts[3]};
"""
    Path(args.out_h).write_text(header, encoding="utf-8")
    Path(args.out_cpp).write_text(source, encoding="utf-8")


if __name__ == "__main__":
    main()
