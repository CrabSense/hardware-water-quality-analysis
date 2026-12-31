import configparser
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]

class BuildIsolation(unittest.TestCase):
    def test_p1_radio_bench_is_separate_and_has_no_actuator_outputs(self):
        cfg = configparser.ConfigParser(interpolation=None)
        cfg.read(ROOT / "tests/espnow-p1/platformio.ini")
        targets = {"eitek-master": 1, "esp32-slave": 0}
        self.assertEqual({s.strip() for s in cfg["platformio"]["default_envs"].split(",")},
                         set(targets))
        for target, role in targets.items():
            flags = cfg["env:" + target]["build_flags"].split()
            self.assertIn("-DBENCH_MASTER=" + str(role), flags)
            self.assertEqual([f for f in flags if f.startswith("-DWQ_")],
                             ["-DWQ_ENABLE_OUTPUTS=0"])

    def test_production_inherits_raw_adc_on_slave_only(self):
        cfg = configparser.ConfigParser(interpolation=None)
        cfg.read(ROOT / "platformio.ini")
        for board in ("eitek", "slave"):
            prod = cfg["env:" + board + "-production"]
            parent = "env:" + board + "-wifi-onboarding"
            self.assertEqual(prod["extends"], parent)
            flags = prod["build_flags"].split()
            self.assertIn("${" + parent + ".build_flags}", flags)
            self.assertIn("-DWQ_PRODUCTION_CANDIDATE=1", flags)
            inherited = cfg[parent]["build_flags"].split()
            self.assertEqual("-DWQ_WIFI_SENSOR_RAW=1" in inherited + flags, board == "slave")
            self.assertNotIn("-DWQ_WIFI_SENSOR_RAW=0", flags)

    def test_legacy_root_is_unconditionally_non_buildable(self):
        first = (ROOT / "CrabSense-Hardware.ino").read_text().splitlines()[0]
        self.assertTrue(first.startswith("#error "), first)

    def test_exact_v2_source_filters(self):
        cfg = configparser.ConfigParser(interpolation=None)
        cfg.read(ROOT / "platformio.ini")
        self.assertEqual(cfg["platformio"]["src_dir"].strip(), "firmware")
        self.assertEqual({x.strip() for x in cfg["platformio"]["default_envs"].split(",")},
                         {"eitek-master", "esp32-slave"})
        targets = {"eitek-master", "esp32-slave", "esp32-camera-bench"}
        radio = {"eitek-espnow-readonly": "eitek-master", "slave-espnow-readonly": "esp32-slave",
                 "eitek-espnow-dryrun": "eitek-master", "slave-espnow-dryrun": "esp32-slave",
                 "eitek-espnow-flow":"eitek-master","slave-espnow-flow":"esp32-slave"}
        onboarding = {"eitek-wifi-onboarding": "eitek-master", "slave-wifi-onboarding": "esp32-slave"}
        self.assertEqual({x[4:] for x in cfg.sections() if x.startswith("env:")},
                         targets | set(radio) | set(onboarding) |
                         {"eitek-gpio-bench", "slave-gpio-bench", "esp32-slave-sensor-check", "slave-wifi-pt100-diagnostic",
                          "eitek-espnow-sensor", "slave-espnow-sensor", "eitek-production", "slave-production"})
        for env, parent in {"eitek-espnow-sensor": "eitek-espnow-readonly",
                            "slave-espnow-sensor": "slave-espnow-readonly"}.items():
            section = cfg["env:" + env]
            self.assertEqual(section["extends"], "env:" + parent)
            self.assertEqual(section["build_src_filter"], "-<*> +<sensor-radio/>")
            self.assertIn("-DWQ_SENSOR_RADIO=1", section["build_flags"])
            self.assertNotIn("WQ_ENABLE_", section["build_flags"])
        for env, parent in onboarding.items():
            section = cfg["env:" + env]
            self.assertEqual(section["extends"], "env:" + parent)
            self.assertIn("-DWQ_WIFI_ONBOARDING=1", section["build_flags"])
            self.assertNotIn("WQ_ENABLE_", section["build_flags"])
        for env, target in radio.items():
            self.assertEqual(cfg["env:" + env]["extends"], "env:" + target)
            self.assertEqual(cfg["env:" + env]["build_src_filter"].strip(), "-<*> +<" + target + "/>")
            self.assertIn("-DWQ_ESPNOW_READONLY=1", cfg["env:" + env]["build_flags"])
            self.assertEqual("-DWQ_ESPNOW_DRYRUN=1" in cfg["env:" + env]["build_flags"], env.endswith("-dryrun"))
            self.assertEqual("-DWQ_ESPNOW_FLOW=1" in cfg["env:"+env]["build_flags"],env.endswith("-flow"))
            self.assertNotIn("WQ_FLOW_PHYSICAL",cfg["env:"+env]["build_flags"])
        for env,target in {"eitek-gpio-bench":"eitek-master","slave-gpio-bench":"esp32-slave"}.items():
            self.assertEqual(cfg["env:"+env]["extends"],"env:"+target)
            self.assertEqual(cfg["env:"+env]["build_src_filter"].strip(),"-<*> +<gpio-bench/>")
            self.assertNotIn("WQ_GPIO_BENCH_ACTIVE_LEVEL",cfg["env:"+env]["build_flags"])
            self.assertIn("lib_deps",cfg["env:"+env])
            self.assertEqual(cfg["env:"+env]["lib_deps"].strip(),"", "GPIO-only build must override inherited sensor dependencies")
        for target in targets:
            self.assertEqual(cfg["env:" + target]["build_src_filter"].strip(),
                             "-<*> +<" + target + "/>")
        self.assertEqual(cfg["env:esp32-camera-bench"]["extends"], "env:esp32-slave")
        sensor = cfg["env:esp32-slave-sensor-check"]
        self.assertEqual(sensor["extends"], "env:esp32-slave")
        self.assertEqual(sensor["build_src_filter"], "-<*> +<esp32-slave/>")
        self.assertIn("-DWQ_SLAVE_SENSOR_CHECK=1", sensor["build_flags"])
        self.assertNotIn("WQ_ENABLE_", sensor["build_flags"])
        self.assertEqual(cfg["env:esp32-slave"]["extra_scripts"], "pre:tools/patch_usb_stream.py")
        self.assertEqual(cfg["env:slave-gpio-bench"]["extra_scripts"], "")
        workflow = (ROOT / ".github/workflows/firmware.yml").read_text()
        builds = re.search(r"env: \[([^\]]+)\]", workflow)
        self.assertIsNotNone(builds)
        self.assertEqual({name.strip() for name in builds[1].split(",")},
                         {section[4:] for section in cfg.sections() if section.startswith("env:")})
        self.assertNotIn("pio run -t upload", workflow)

    def test_wifi_pt100_is_an_isolated_slave_diagnostic(self):
        cfg = configparser.ConfigParser(interpolation=None)
        cfg.read(ROOT / "platformio.ini")
        target = "env:slave-wifi-pt100-diagnostic"
        self.assertEqual(cfg[target]["extends"], "env:slave-wifi-onboarding")
        flags = cfg[target]["build_flags"].split()
        self.assertIn("${env:slave-wifi-onboarding.build_flags}", flags)
        self.assertIn("-DWQ_WIFI_PT100_DIAG=1", flags)
        self.assertIn("-DWQ_SLAVE_WIFI_RECOVERY=1", flags)
        self.assertIn("-DWQ_PT100_WIRES=3", flags)
        self.assertFalse(any("WQ_FLOW" in f or "WQ_ESPNOW" in f for f in flags))
        for name in cfg.sections():
            if name != target:
                self.assertNotIn("WQ_WIFI_PT100_DIAG", cfg[name].get("build_flags", ""))
                self.assertNotIn("WQ_SLAVE_WIFI_RECOVERY", cfg[name].get("build_flags", ""))

    def test_default_control_flags_are_off(self):
        cfg = configparser.ConfigParser(interpolation=None)
        cfg.read(ROOT / "platformio.ini")
        for section in cfg.sections():
            flags = cfg[section].get("build_flags", "")
            if section in ("env:eitek-production", "env:slave-production"):
                self.assertIn("-DWQ_FLOW_PHYSICAL=1", flags)
                self.assertIn("-DWQ_ENABLE_OUTPUTS=1", flags)
                self.assertNotIn("WQ_FLOW_HARDWARE_CONFIRMED", flags)
                self.assertNotIn("WQ_ACTIVE_LEVEL", flags)
            else:
                self.assertIsNone(re.search(r"-D\s*WQ_ENABLE_[A-Z0-9_]+(?:\s|=|$)", flags))
        for path, names in {
            "firmware/shared/Hardware.h": ["OUTPUTS", "RS485"],
            "firmware/eitek-master/main.cpp": [
                "CLEAN_SUPERVISED", "BATCH_SUPERVISED", "NH3_SUPERVISED",
                "NO3_SUPERVISED", "NO2_SUPERVISED", "CAL_PULSE"],
            "firmware/esp32-slave/main.cpp": ["CAL_PULSE", "PT100"],
        }.items():
            source = (ROOT / path).read_text()
            for name in names:
                flag = "WQ_ENABLE_" + name
                self.assertRegex(source, rf"#ifndef\s+{flag}\s*\n#define\s+{flag}\s+0\s*\n#endif")

if __name__ == "__main__":
    unittest.main()
