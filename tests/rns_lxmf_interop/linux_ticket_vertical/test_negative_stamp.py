"""Check ticket-negative fixtures against the real pinned upstream PoW oracle."""
import ast
import hashlib
from pathlib import Path
import unittest

import RNS


# The vertical driver has real native-process setup at module scope. Extract its
# unchanged helper AST, rather than importing it or replacing the official SDK.
source = Path(__file__).with_name('reference.py')
tree = ast.parse(source.read_text(encoding='utf-8'))
helpers = [node for node in tree.body if isinstance(node, ast.FunctionDef)
           and node.name == 'invalid_ticket_stamp']
assert len(helpers) == 1
namespace = {'RNS': RNS}
exec(compile(ast.Module(body=helpers, type_ignores=[]), str(source), 'exec'), namespace)
invalid_ticket_stamp = namespace['invalid_ticket_stamp']


class NegativeStampTests(unittest.TestCase):
    def test_zero_stamp_can_be_valid_pow(self):
        # Find a deterministic message hash for which the old all-zero negative
        # control is accepted as PoW, then require the fixture helper to reject it.
        for index in range(256):
            message_hash = hashlib.sha256(b'wrong-ticket-regression' + index.to_bytes(2, 'big')).digest()
            workblock = RNS.Stamps.stamp_workblock(message_hash)
            if RNS.Stamps.stamp_valid(bytes(16), 3.25, workblock):
                break
        else:
            self.fail('Deterministic corpus did not exercise valid zero-stamp PoW')
        ticket_stamp = RNS.Identity.truncated_hash(bytes(range(16)) + message_hash)
        candidate = invalid_ticket_stamp(message_hash, ticket_stamp, 3.25)
        self.assertEqual(len(candidate), 16)
        self.assertNotEqual(candidate, ticket_stamp)
        self.assertFalse(RNS.Stamps.stamp_valid(candidate, 3.25, workblock))
        self.assertEqual(candidate, invalid_ticket_stamp(message_hash, ticket_stamp, 3.25))

    def test_matching_ticket_is_not_a_negative(self):
        message_hash = hashlib.sha256(b'ticket-match-control').digest()
        candidate = invalid_ticket_stamp(message_hash, bytes(16), 3.25)
        self.assertNotEqual(candidate, bytes(16))
        workblock = RNS.Stamps.stamp_workblock(message_hash)
        self.assertFalse(RNS.Stamps.stamp_valid(candidate, 3.25, workblock))

    def test_no_negative_when_zero_cost_accepts_every_stamp(self):
        message_hash = hashlib.sha256(b'zero-cost-control').digest()
        with self.assertRaises(AssertionError):
            invalid_ticket_stamp(message_hash, bytes(16), 0)


if __name__ == '__main__':
    unittest.main()
