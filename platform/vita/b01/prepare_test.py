import pathlib
import tempfile
import unittest
from prepare import inventory, audit

class PrepTest(unittest.TestCase):
    def test_assets(self):
        with tempfile.TemporaryDirectory() as d:
            root = pathlib.Path(d)
            (root / "a").write_bytes(b"abc")
            (root / "b").write_bytes(b"abc")
            (root / "c").write_bytes(b"abcd")
            result = inventory(root)
            self.assertEqual((result["files"], result["bytes"], result["unique_bytes"],
                              result["potential_duplicate_bytes"]), (3, 10, 7, 3))
    def test_audit(self):
        with tempfile.TemporaryDirectory() as d:
            root = pathlib.Path(d)
            (root / "sdk/runtime").mkdir(parents=True)
            (root / "sdk/runtime/test.cpp").write_text("auto p = base + a;\nmmap(0);\n")
            result = audit(root)
            self.assertEqual(result["count"], 2)
            self.assertFalse(result["generated_present"])
if __name__ == "__main__":
    unittest.main()
