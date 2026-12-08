#!/usr/bin/env python3
"""Run the actual POSIX shell selector against isolated Linux sysfs fixtures."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

SCRIPT = Path(__file__).resolve().parents[1] / "files/airoha-l2b-auto"

class Profiles(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.env = dict(os.environ, L2B_SYS=str(self.root / "sys"),
                        L2B_PROC=str(self.root / "proc"),
                        L2B_STATE=str(self.root / "state"), TEST_ROOT=str(self.root))
        self.param = self.root / "sys/module/an7581_bsp_ppe/parameters/bridge_l2b_vids"
        self.param.parent.mkdir(parents=True)
        self.param.write_text("10\n")
        self.modules = self.root / "modules"
        self.modules.write_text("an7581-bsp-ppe usb_offload=1\n")
        self.env["L2B_MODULES"] = str(self.modules)
        (self.root / "proc/net/vlan").mkdir(parents=True)
        self.vlans = self.root / "proc/net/vlan/config"
        self.vlans.write_text("VLAN Dev name | VLAN ID | Device\n")
        bindir = self.root / "bin"
        bindir.mkdir()
        for name, body in {
            "uci": 'key=${3##*.}; cat "$TEST_ROOT/$key" 2>/dev/null',
            "bridge": 'cat "$TEST_ROOT/bridge-table"',
            "logger": 'exit 0',
            # Selection/rollback tests only; target uses real util-linux flock.
            "flock": 'exit 0',
        }.items():
            p = bindir / name
            p.write_text("#!/bin/sh\n" + body + "\n")
            p.chmod(0o755)
        self.env["PATH"] = str(bindir) + ":" + os.environ["PATH"]
        self.cfg("enabled", "1")
        self.cfg("auto", "1")

    def cfg(self, name, value):
        (self.root / name).write_text(value)

    def bridge(self, name="br-test", filtering=0, ports=("lan2", "lan3")):
        b = self.root / "sys/class/net" / name
        (b / "bridge").mkdir(parents=True)
        (b / "bridge/vlan_filtering").write_text(str(filtering))
        (b / "brif").mkdir()
        for port in ports:
            (b / "brif" / port).touch()

    def run_script(self, action="plan", ok=True):
        r = subprocess.run(["sh", str(SCRIPT), action], env=self.env,
                           capture_output=True, text=True)
        if ok:
            self.assertEqual(r.returncode, 0, r.stderr)
        else:
            self.assertNotEqual(r.returncode, 0, r.stdout)
        return r.stdout.strip()

    def test_untagged_and_upper_vlan(self):
        self.bridge()
        self.vlans.write_text("anything | 46 | br-test\nanything-else | 47 | br-test\nwan | 12 | wan0\n")
        self.assertEqual(self.run_script(), "46,47")

    def test_filtering_shared_only_and_ranges(self):
        self.bridge(filtering=1)
        (self.root / "bridge-table").write_text(
            "port vlan-id\nlan2 46-47\n 50\nlan3 46-47\nbr-test 50\n")
        self.assertEqual(self.run_script(), "46,47")

    def test_capacity_fail_preserves(self):
        self.cfg("vids", "1 2 3 4 5 6")
        self.run_script("apply", ok=False)
        self.assertEqual(self.param.read_text(), "10\n")

    def test_invalid_rejected(self):
        for value in ("0", "4095", "-1", "47x", "2 65535"):
            self.cfg("vids", value)
            self.run_script("apply", ok=False)
            self.assertEqual(self.param.read_text(), "10\n")

    def test_manual_exclude_dedup(self):
        self.bridge()
        self.cfg("vids", "47 47 48")
        self.cfg("exclude", "48")
        self.assertEqual(self.run_script(), "47")

    def test_single_port_and_scope(self):
        self.bridge(ports=("lan2",))
        self.bridge("br-other")
        self.cfg("bridges", "br-test")
        self.assertEqual(self.run_script(), "")

    def test_apply_idempotent_restore(self):
        self.bridge()
        self.cfg("vids", "46")
        self.run_script("apply")
        self.assertEqual(self.param.read_text(), "46\n")
        self.run_script("apply")
        self.run_script("restore")
        self.assertEqual(self.param.read_text(), "10\n")

    def test_restore_refuses_other_writer(self):
        self.bridge()
        self.cfg("vids", "46")
        self.run_script("apply")
        self.param.write_text("11\n")
        self.run_script("restore", ok=False)
        self.assertEqual(self.param.read_text(), "11\n")

    def test_disabled(self):
        self.cfg("enabled", "0")
        self.run_script("apply")
        self.assertEqual(self.param.read_text(), "10\n")

    def test_readonly_stages_without_runtime_write(self):
        self.bridge()
        self.cfg("vids", "46")
        self.param.chmod(0o444)
        self.run_script("apply")
        self.assertEqual(self.param.read_text(), "10\n")
        self.assertEqual(self.modules.read_text(),
                         "an7581-bsp-ppe usb_offload=1 bridge_l2b_vids=46\n")
        self.assertIn("pending-driver-reload-or-reboot", self.run_script("status"))
        self.run_script("restore")
        self.assertEqual(self.modules.read_text(), "an7581-bsp-ppe usb_offload=1\n")

    def test_autoload_external_writer_preserved(self):
        self.bridge()
        self.cfg("vids", "46")
        self.run_script("apply")
        self.modules.write_text("an7581-bsp-ppe usb_offload=0\n")
        self.run_script("restore", ok=False)
        self.assertIn("usb_offload=0", self.modules.read_text())

    def test_missing_owned_autoload_created_and_removed(self):
        self.bridge()
        self.cfg("vids", "46")
        self.modules.unlink()
        self.param.chmod(0o444)
        self.run_script("apply")
        self.assertEqual(self.modules.read_text(), "an7581-bsp-ppe bridge_l2b_vids=46\n")
        self.run_script("restore")
        self.assertFalse(self.modules.exists())

    def test_profiles_match_does_not_claim_engine_active(self):
        self.cfg("auto", "0")
        self.cfg("vids", "10")
        self.assertIn("profiles-match-engine-not-active", self.run_script("status"))
        driver = self.root / "sys/bus/platform/drivers/an7581-bsp-ppe/device"
        driver.mkdir(parents=True)
        (driver / "status").write_text("initialized=1 admission=1 failed=0\nnative_l2b=1\n")
        self.assertIn("state=active\n", self.run_script("status"))

    def test_incompatible_mac_prefix_blocks_staging(self):
        self.bridge()
        self.cfg("vids", "46")
        for name, mac in (("lan2", "00:11:22:33:44:55"),
                          ("zmesh0", "02:00:00:00:19:0a")):
            n = self.root / "sys/class/net" / name
            n.mkdir()
            (n / "type").write_text("1")
            (n / "flags").write_text("0x1003")
            (n / "address").write_text(mac)
        self.run_script("apply", ok=False)
        self.assertEqual(self.param.read_text(), "10\n")
        self.assertEqual(self.modules.read_text(), "an7581-bsp-ppe usb_offload=1\n")

    def test_busy_module_refuses_manual_activation(self):
        self.cfg("auto", "0")
        self.cfg("vids", "46")
        (self.param.parent.parent / "refcnt").write_text("2")
        r = subprocess.run(["sh", str(SCRIPT), "activate"], env=self.env,
                           capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("PPE module is in use", r.stderr)
        self.assertEqual(self.param.read_text(), "10\n")
        self.assertEqual(self.modules.read_text(), "an7581-bsp-ppe usb_offload=1\n")

    def test_missing_driver(self):
        self.param.unlink()
        self.run_script(ok=False)

if __name__ == "__main__":
    unittest.main()
