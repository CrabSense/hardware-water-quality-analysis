import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location(
    "negative", Path(__file__).resolve().parents[1] / "tools/prepare_espnow_negative.py")
negative = importlib.util.module_from_spec(spec)
spec.loader.exec_module(negative)

class NegativeTests(unittest.TestCase):
    def setUp(self):
        self.pmk = "constexpr uint8_t PMK[16]={" + ",".join(["0x11"]*16) + "};"
        self.lmk = "constexpr uint8_t LMK[16]={" + ",".join(["0x22"]*16) + "};"
        self.auth = "constexpr uint8_t AUTH[32]={" + ",".join(["0x33"]*32) + "};"
        self.source = "\n".join(["MASTER_MAC=1", "SLAVE_MAC=2", self.pmk,self.lmk,self.auth])

    def test_missing(self):
        self.assertIsNone(negative.variant(self.source,"missing"))

    def test_wrong_lmk_changes_only_one_bit(self):
        self.assertEqual(negative.variant(self.source,"wrong-lmk"),
                         self.source.replace(self.lmk,self.lmk.replace("0x22","0x23",1)))

    def test_wrong_auth_changes_only_one_bit(self):
        self.assertEqual(negative.variant(self.source,"wrong-auth"),
                         self.source.replace(self.auth,self.auth.replace("0x33","0x32",1)))

    def test_reject_duplicate_or_missing_declaration(self):
        for source in (self.pmk, self.source + self.auth):
            with self.assertRaises(ValueError):
                negative.variant(source,"wrong-auth")

    def test_invalid_case(self):
        with self.assertRaises(ValueError):
            negative.variant(self.source,"other")

if __name__ == "__main__":
    unittest.main()
