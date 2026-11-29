#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Verify OVMF discovery across the supported Linux package layouts."""

from pathlib import Path
import tempfile

import ovmf_firmware


def write_image(path, size, *, raw=True):
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("wb") as image:
        image.write(bytes(40) + b"_FVH" if raw else b"QFI\xfb")
        image.truncate(size)


def main():
    with tempfile.TemporaryDirectory(prefix="ovmf-layout-") as scratch:
        share = Path(scratch)
        def selected(environment=None):
            return tuple(ovmf_firmware.default_path(
                kind, system="Linux", share_root=share, environ=environment or {})
                for kind in ("code", "vars"))

        arch_code = share / "edk2/x64/OVMF_CODE.4m.fd"
        arch_vars = share / "edk2/x64/OVMF_VARS.4m.fd"
        debian_code = share / "OVMF/OVMF_CODE_4M.fd"
        debian_vars = share / "OVMF/OVMF_VARS_4M.fd"
        fedora_code = share / "edk2/ovmf/OVMF_CODE.fd"
        fedora_vars = share / "edk2/ovmf/OVMF_VARS.fd"
        missing = (Path("OVMF_CODE_SOURCE"), Path("OVMF_VARS_SOURCE"))

        write_image(arch_code, 3653632)
        write_image(debian_vars, 540672)
        assert selected() == missing  # Never combine parts from separate layouts.

        write_image(fedora_code, 1966080)
        write_image(fedora_vars, 131072)
        write_image(fedora_code.with_name("OVMF_CODE_4M.qcow2"), 3653632, raw=False)
        write_image(fedora_vars.with_name("OVMF_VARS_4M.qcow2"), 540672, raw=False)
        assert selected() == (fedora_code, fedora_vars)

        write_image(debian_code, 3653632)
        assert selected() == (debian_code, debian_vars)
        write_image(arch_vars, 540672)
        assert selected() == (arch_code, arch_vars)

        write_image(arch_vars, 131072)
        assert selected() == (debian_code, debian_vars)
        arch_vars.unlink()
        write_image(debian_code, 3653632, raw=False)
        assert selected() == (fedora_code, fedora_vars)
        fedora_vars.unlink()
        assert selected() == missing

        override_code = share / "custom/code.fd"
        override_vars = share / "custom/vars.fd"
        environment = {
            "OVMF_CODE_SOURCE": str(override_code),
            "OVMF_VARS_SOURCE": str(override_vars),
            "OVMF_CODE": "legacy-code.fd",
            "OVMF_VARS": "legacy-vars.fd",
        }
        assert selected(environment) == (override_code, override_vars)
        assert selected({"OVMF_CODE": "legacy-code.fd", "OVMF_VARS": "legacy-vars.fd"}) == (
            Path("legacy-code.fd"), Path("legacy-vars.fd"))

    print("OVMF firmware discovery passed (Arch, Debian, Fedora, rejection and overrides)")


if __name__ == "__main__":
    main()
