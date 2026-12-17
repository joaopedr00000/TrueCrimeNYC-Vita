import unittest
from adapt_guest import adapt, instrument
class AdapterTests(unittest.TestCase):
    def test_xmm(self):
        self.assertEqual(adapt("ctx.xmm[0] = *X86_PTR(X86Xmm, ea);"),"ctx.xmm[0] = x86_guest_load_xmm(base,ea);")
        self.assertEqual(adapt("*X86_PTR(X86Xmm, ea) = ctx.xmm[2];"),"x86_guest_store_xmm(base,ea,ctx.xmm[2]);")
    def test_bulk(self):
        self.assertIn("x86_guest_span(base,ea + 28u,10)",adapt("x87_store80(X86_PTR(uint8_t, ea + 28u), X87_ST(0));"))
        self.assertIn("x86_guest_span(base,ea + 12,16)",adapt("std::memset(X86_PTR(uint8_t, ea + 12), 0, 16);"))
    def test_profile(self):
        code = "X86_EXTERN_FUNC(__imp__sub_12345678);\nX86_FUNC(__imp__sub_12345678) {\nreturn;\n}\nX86_WEAK_FUNC(sub_12345678, __imp__sub_12345678)"
        out, count = instrument(code)
        self.assertEqual(count, 1)
        self.assertIn("tcnyc::profile::Scope tcnyc_profile_scope(0x12345678u);", out)
        with self.assertRaises(ValueError): instrument("X86_EXTERN_FUNC(__imp__sub_12345678);")
    def test_reject(self):
        with self.assertRaises(ValueError):adapt("memcpy(X86_PTR(uint8_t, ea), src, n);")
        self.assertEqual(adapt("__atomic_exchange_n(X86_PTR(uint32_t, ea), 1, 0);"),"__atomic_exchange_n(X86_PTR(uint32_t, ea), 1, 0);")
if __name__=="__main__":unittest.main()
