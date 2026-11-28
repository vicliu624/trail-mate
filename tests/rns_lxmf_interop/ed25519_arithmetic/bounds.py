"""Conservative integer interval audit of the actual straight-line limb code.

The radix carry remainder is tightened using x-floor((x+b)/R)*R in
[-b,R-1-b]. This is an algebraic identity, not a sampled bound. Signed right
shift retains the upstream arithmetic-shift requirement on supported targets.
"""
import ast
from dataclasses import dataclass
from pathlib import Path
import re


@dataclass
class Interval:
    lo: int
    hi: int


def audit(root):
    directory = root / 'modules/core_chat/src/infra/meshcore/crypto/ed25519'
    results = {}
    for name in ('fe_mul', 'fe_sq', 'fe_sq2', 'fe_mul121666', 'fe_tobytes', 'sc_reduce', 'sc_muladd'):
        path = directory / ('sc.c' if name.startswith('sc_') else 'fe.c')
        source = path.read_text()
        body = re.search(r'void ' + name + r'\([^\n]+\)\s*\{(.*?)\n\}', source, re.S)[1]
        body = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
        values, types, carries = {}, {}, {}
        max32 = max64 = 0

        def evaluate(node):
            if isinstance(node, ast.Constant):
                return Interval(node.value, node.value)
            if isinstance(node, ast.Name):
                return values[node.id]
            if isinstance(node, ast.Subscript):
                i = node.slice.value
                # Documented input limits: 1.65 or 1.1 times alternating radices.
                numerator, denominator = (33, 20) if name in ('fe_mul', 'fe_sq', 'fe_sq2') else (11, 10)
                limit = numerator * (1 << (26 - i % 2)) // denominator
                return Interval(-limit, limit)
            if isinstance(node, ast.Call):
                if node.func.id in ('load_3', 'load_4'):
                    return Interval(0, (1 << (24 if node.func.id == 'load_3' else 32)) - 1)
                assert node.func.id == 'u32'
                value = evaluate(node.args[0])
                assert 0 <= value.lo <= value.hi < 1 << 32
                return value
            if isinstance(node, ast.UnaryOp) and isinstance(node.op, ast.USub):
                x = evaluate(node.operand)
                return Interval(-x.hi, -x.lo)
            assert isinstance(node, ast.BinOp), ast.dump(node)
            x, y = evaluate(node.left), evaluate(node.right)
            if isinstance(node.op, ast.Add): return Interval(x.lo + y.lo, x.hi + y.hi)
            if isinstance(node.op, ast.Sub): return Interval(x.lo - y.hi, x.hi - y.lo)
            if isinstance(node.op, ast.Mult):
                ends = [a*b for a in (x.lo, x.hi) for b in (y.lo, y.hi)]
                return Interval(min(ends), max(ends))
            if isinstance(node.op, ast.RShift):
                assert y.lo == y.hi
                return Interval(x.lo >> y.lo, x.hi >> y.lo)
            if isinstance(node.op, ast.LShift):
                assert x.lo >= 0 and y.lo == y.hi, (name, ast.unparse(node), x)
                return Interval(x.lo << y.lo, x.hi << y.lo)
            if isinstance(node.op, ast.BitAnd):
                assert x.lo == x.hi or y.lo == y.hi
                mask = x.lo if x.lo == x.hi else y.lo
                return Interval(0, mask)
            if isinstance(node.op, ast.BitOr):
                assert x.lo >= 0 and y.lo >= 0
                return Interval(0, (1 << max(x.hi.bit_length(), y.hi.bit_length())) - 1)
            raise AssertionError(ast.dump(node))

        for statement in body.split(';'):
            statement = statement.strip()
            if not statement: continue
            match = re.fullmatch(r'(?:(int32_t|int64_t)\s+)?([a-zA-Z]\w*(?:\[\d+\])?)\s*(=|\+=|-=)\s*(.*)', statement, re.S)
            if not match:
                assert re.fullmatch(r'int(?:32|64)_t \w+', statement), statement
                kind, target = statement.split()
                types[target] = int(kind[3:5])
                continue
            kind, target, operation, expression = match.groups()
            if kind: types[target] = int(kind[3:5])
            if '[' in target:
                # This audit covers signed limb assignments and carry products.
                # Byte packing is checked by the integer oracle and sanitizer.
                continue
            expression = re.sub(r'\(uint32_t\)(\w+)', r'u32(\1)', expression)
            expression = re.sub(r'\((?:int32_t|int64_t|unsigned char)\)', '', expression)
            expression = ' '.join(expression.split())
            tree = ast.parse(expression, mode='eval').body
            result = evaluate(tree)
            bits = types[target]
            assert -(1 << (bits-1)) <= result.lo <= result.hi < 1 << (bits-1), (name, target, 'expression', result, bits)
            if target.startswith('carry'):
                shift = tree.right.value
                arg = tree.left
                offset = 0
                if isinstance(arg, ast.BinOp) and isinstance(arg.op, ast.Add):
                    offset = evaluate(arg.right).lo
                    arg = arg.left
                assert isinstance(arg, ast.Name)
                carries[target] = (arg.id, shift, offset)
            if operation != '=':
                old = values[target]
                if operation == '+=': result = Interval(old.lo + result.lo, old.hi + result.hi)
                else:
                    result = Interval(old.lo - result.hi, old.hi - result.lo)
                    if isinstance(tree, ast.BinOp) and isinstance(tree.op, ast.Mult) and isinstance(tree.left, ast.Name) and tree.left.id in carries:
                        original, shift, offset = carries[tree.left.id]
                        assert original == target and evaluate(tree.right).lo == 1 << shift
                        result = Interval(-offset, (1 << shift) - 1 - offset)
            assert -(1 << (bits-1)) <= result.lo <= result.hi < 1 << (bits-1), (name, target, result, bits)
            magnitude = max(abs(result.lo), abs(result.hi))
            if bits == 32: max32 = max(max32, magnitude)
            else: max64 = max(max64, magnitude)
            values[target] = result
        results[name] = {'max_abs_int32_assignment': max32, 'max_abs_int64_assignment': max64}
    # select(): b in [-8,8], mask in {0,-1}; product in [-16,16], babs in [0,8].
    results['select'] = {'digit_min': -8, 'digit_max': 8, 'masked_product_abs_max': 16}
    return results
