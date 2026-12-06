import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from usb_stream_abi import patch_header, BLOCK, VERSION

class UsbStreamAbi(unittest.TestCase):
    source = ('#include <stdint.h>\nstruct urb_s {\n'
              '    void *usb_host_client;  // comment\n'
              '    bool usb_host_inflight; // comment\n};\n')

    def test_patch_and_idempotence(self):
        result = patch_header(self.source)
        self.assertIn(VERSION, result)
        self.assertIn('usb_host_client;  // comment\n' + BLOCK
                      + '\n    bool usb_host_inflight;', result)
        self.assertEqual(patch_header(result), result)

    def test_reject_unknown_or_partial_layout(self):
        for bad in ('', self.source.replace('usb_host_inflight', 'other'),
                    self.source.replace('    bool', '    size_t usb_host_header_size;\n    bool'),
                    self.source + self.source):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                patch_header(bad)

if __name__ == '__main__':
    unittest.main()
