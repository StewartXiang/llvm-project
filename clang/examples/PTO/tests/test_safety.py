# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
import unittest

from test_frontend import TESTS, compile_fixture


class DeclarationSafety(unittest.TestCase):
    def reject(self, name, reason):
        result = compile_fixture(TESTS / 'negative' / (name + '.cpp'))
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertEqual(result.stdout, '')
        self.assertRegex(result.stderr, rf'{name}\.cpp:\d+:\d+: error: PTO: {reason}')

    def test_vla_alias(self):
        self.reject('vla_alias', 'unsupported variably modified type alias')

    def test_vla_pointer_alias(self):
        self.reject('vla_pointer_alias', 'unsupported variably modified type alias')

    def test_cleanup_tile(self):
        self.reject('cleanup_tile', 'unsupported cleanup attribute')

    def test_cleanup_constexpr(self):
        self.reject('cleanup_constexpr', 'unsupported cleanup attribute')

    def test_cleanup_loop(self):
        self.reject('cleanup_loop', 'unsupported cleanup attribute')
