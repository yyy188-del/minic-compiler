import os
import subprocess
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
COMPILER = os.path.join(ROOT, "minic.exe")


def run(*args, expect_ok=True):
    p = subprocess.run(args, cwd=ROOT, text=True, capture_output=True)
    if expect_ok and p.returncode != 0:
        raise AssertionError(f"command failed: {args}\n{p.stdout}\n{p.stderr}")
    if not expect_ok and p.returncode == 0:
        raise AssertionError(f"command unexpectedly succeeded: {args}")
    return p


def compile_and_run(name, mode, stdin=None):
    source = os.path.join(ROOT, "examples", name + ".mc")
    with tempfile.TemporaryDirectory() as td:
        asm = os.path.join(td, "case.s")
        exe = os.path.join(td, "case.exe")
        run(COMPILER, source, mode, asm)
        run("gcc", asm, "-o", exe)
        p = subprocess.run([exe], cwd=ROOT, input=stdin, text=True, capture_output=True)
        assert p.returncode == 0, f"{name} {mode}: executable failed: {p.stderr}"
        return p.stdout.strip()


def ir(name, mode):
    source = os.path.join(ROOT, "examples", name + ".mc")
    return run(COMPILER, source, mode).stdout


def reject(name, expected_text):
    source = os.path.join(ROOT, "examples", name + ".mc")
    p = run(COMPILER, source, "--ir", expect_ok=False)
    assert expected_text in p.stderr, (name, p.stderr)


if __name__ == "__main__":
    cases = [
        ("basic", "12", None),
        ("control", "7", None),
        ("shortcircuit", "7", None),
        ("shortcircuit_or", "7", None),
        ("scope", "2\n1", None),
        ("nested_scope", "12\n11\n10", None),
        ("nested_control", "21", None),
        ("io", "42", "41\n"),
        ("repeated_expr", "70", None),
        ("repeated_runtime", "30", "3\n5\n"),
        ("dag_redefined_rep", "15\n15", "3\n5\n"),
        ("dead_assignment", "2", None),
    ]
    for case, expected, stdin in cases:
        for mode in ("--asm", "--asm-raw"):
            got = compile_and_run(case, mode, stdin)
            assert got == expected, f"{case} {mode}: expected {expected!r}, got {got!r}"

    raw_ir = ir("repeated_runtime", "--ir-raw")
    optimized_ir = ir("repeated_runtime", "--ir")
    assert raw_ir.count("(*,") == 2, raw_ir
    assert optimized_ir.count("(*,") == 1, optimized_ir

    reject("redeclare", "redeclaration")
    divzero_ir = ir("divzero", "--ir")
    assert "(/," in divzero_ir, f"division by zero was incorrectly folded: {divzero_ir}"
    reject("undeclared", "undeclared variable")
    reject("syntax_error", "expected")
    reject("lex_error", "illegal character")
    print("all tests passed (optimized/raw differential plus IR assertions)")
