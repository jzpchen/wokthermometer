"""Cross-VLAN HTTP Push OTA uploader for PlatformIO.

Uses a single outbound HTTP POST so it works across routed IoT VLANs even when
mDNS and IoT->LAN reverse TCP callbacks are blocked by firewall rules.

Usage:
    OTA_IP=192.168.x.x pio run -e ota -t upload
"""
import os
import subprocess
import sys

Import("env")  # type: ignore  # noqa: F821


def http_ota_upload(source, target, env):
    firmware_path = str(source[0])
    ota_ip = os.environ.get("OTA_IP") or env.GetProjectOption("custom_ota_ip", "")
    if not ota_ip:
        print("ERROR: Set OTA_IP=<device-ip-or-host> or custom_ota_ip in platformio.ini")
        sys.exit(1)

    url = f"http://{ota_ip}/ota"
    print(f"\n>>> Pushing firmware ({os.path.getsize(firmware_path)} bytes) to {url} ...")
    cmd = [
        "curl",
        "-f",
        "--progress-bar",
        "--connect-timeout", "8",
        "--max-time", "90",
        "-F", f"firmware=@{firmware_path}",
        url,
    ]
    result = subprocess.run(cmd)
    print()
    if result.returncode != 0:
        print(f"ERROR: HTTP OTA upload to {url} failed (exit {result.returncode}).")
        sys.exit(result.returncode)
    print(">>> HTTP OTA upload complete! Device is rebooting into new firmware.")


env.Replace(UPLOADCMD=http_ota_upload)  # type: ignore  # noqa: F821
