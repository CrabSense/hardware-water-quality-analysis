import unittest
import zlib
from tools.listen_bench_camera import Listener

class PassiveCamera(unittest.TestCase):
    def setUp(self):
        self.data=b"\xff\xd8\x01\x02\xff\xd9"
        self.header=f"CAM BEGIN 7 1 320 240 6 {zlib.crc32(self.data):08x}"
        self.l=Listener()
    def test_receive(self):
        self.assertIsNone(self.l.feed("FLOW SIM OUTPUT ch=1"))
        self.l.feed(self.header)
        self.l.feed("CAM DATA 7 0 ffd80102ffd9")
        self.assertEqual(self.l.feed("CAM END 7")[2],self.data)
        self.assertIsNone(self.l.current)
    def test_mixed(self):
        self.l.feed(self.header)
        with self.assertRaises(ValueError): self.l.feed("CAM DATA 8 0 ffd8")
        self.assertIsNone(self.l.current)
    def test_no_begin(self):
        with self.assertRaises(ValueError): self.l.feed("CAM END 7")
    def test_error(self):
        self.l.feed(self.header)
        with self.assertRaises(ValueError): self.l.feed("CAM ERROR 7 timeout")
        self.assertIsNone(self.l.current)
