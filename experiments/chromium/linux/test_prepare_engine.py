import unittest

from prepare_engine import patch_x11, replace_once


class PatchTests(unittest.TestCase):
    def test_requires_unique_anchor(self):
        for source in ("", "old old"):
            with self.assertRaises(ValueError):
                replace_once(source, "old", "new")

    def test_child_parent_is_set_before_window_creation(self):
        source = """namespace ui {
  override_redirect_ = req.override_redirect.has_value();
  req.parent = x_root_window_;
  connection_->CreateWindow(req);
}"""
        patched = patch_x11(source)
        self.assertLess(patched.index("? static_cast<x11::Window>(eidos_creation_parent)"),
                        patched.index("connection_->CreateWindow(req)"))
        self.assertIn("req.override_redirect = x11::Bool32(true)", patched)
        self.assertIn("thread_local uint32_t", patched)
        with self.assertRaises(ValueError):
            patch_x11(patched)


if __name__ == "__main__":
    unittest.main()
