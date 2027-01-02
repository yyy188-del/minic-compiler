import os
import shutil
import subprocess
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
COMPILER = os.path.join(ROOT, "minic.exe")


def case_path(name):
    demo = os.path.join(ROOT, 'examples', name + '.mc')
    return demo if os.path.isfile(demo) else os.path.join(ROOT, 'tests', 'fixtures', name + '.mc')


def run(*args, expect_ok=True):
    p = subprocess.run(args, cwd=ROOT, text=True, errors='replace', capture_output=True)
    if expect_ok and p.returncode != 0:
        raise AssertionError(f"command failed: {args}\n{p.stdout}\n{p.stderr}")
    if not expect_ok and p.returncode == 0:
        raise AssertionError(f"command unexpectedly succeeded: {args}")
    return p



# 分别检验编译、汇编链接和执行。生成程序的退出码按样例解释，return 1 不表示编译失败。
def compile_and_run(name, mode, stdin=None, expected_exit=0):
    source = case_path(name)
    # Windows 上 case.exe 刚退出时句柄可能尚未完全释放，TemporaryDirectory 清理
    # 会抛 PermissionError（Python 3.8/3.9 的已知问题），这里改为手动清理并忽略错误。
    td = tempfile.mkdtemp(prefix="minic-test-")
    try:
        asm = os.path.join(td, "case.s")
        exe = os.path.join(td, "case.exe")
        run(COMPILER, source, mode, asm)
        run("gcc", asm, "-o", exe)
        p = subprocess.run([exe], cwd=ROOT, input=stdin, text=True, errors='replace', capture_output=True)
        assert p.returncode == expected_exit, (name, mode, p.returncode, expected_exit, p.stderr)
        return p.stdout.strip()
    finally:
        shutil.rmtree(td, ignore_errors=True)


def ir(name, mode):
    source = case_path(name)
    return run(COMPILER, source, mode).stdout


def reject(name, expected_text):
    source = case_path(name)
    p = run(COMPILER, source, "--ir", expect_ok=False)
    assert expected_text in p.stderr, (name, p.stderr)


if __name__ == "__main__":
    cases = [
        ("initializer", "7\n2.5\n65", None),
        ("basic", "12", None),
        # 五个结果竞争四个寄存器，跨 printf 和条件分支继续使用。
        ("reg_pressure", "30\n6", "3\n"),
        ("reg_pressure", "-10\n-10", "-5\n"),
        ("typed_values", "2.5\n66\n1\n1", "0.5\n"),
        ("typed_values", "1.5\n66\n0\n1", "-0.5\n"),
        ("control", "7", None),
        ("shortcircuit", "7", None),
        ("shortcircuit_or", "7", None),
        ("nested_scope", "12\n11\n10", None),
        ("nested_control", "21", None),
        ("repeated_runtime", "30", "3\n5\n"),
        ("dag_redefined_rep", "15\n15", "3\n5\n"),
        ("dead_div_input", "2", "4\n"),
        ("dead_assignment", "2", None),
        ("precedence", "0", None),
        ("negative_compare", "1", None),
        ("empty_for", "3", None),
        ("nested_shortcircuit", "0", None),
    ]
    for case, expected, stdin in cases:
        for mode in ("--asm", "--asm-raw"):
            got = compile_and_run(case, mode, stdin)
            assert got == expected, f"{case} {mode}: expected {expected!r}, got {got!r}"

    for mode in ("--asm", "--asm-raw"):
        assert compile_and_run("logical_return", mode, expected_exit=1) == "1"
        # 五个双精度值竞争四个 XMM，覆盖两条分支和浮点返回值截断。
        for data, output, code in (("0.5\n1\n", "17.5\n14", 30),
                                   ("-5.5\n1\n", "-12.5\n-16", 0)):
            got = compile_and_run("float_reg_pressure", mode, data, expected_exit=code)
            assert got == output, (mode, data, got)
    # 输出正确不代表使用了浮点寄存器池：检查分配和后续复用。
    with tempfile.TemporaryDirectory() as td:
        asm = os.path.join(td, "pressure.s")
        run(COMPILER, case_path("float_reg_pressure"), "--asm", asm)
        with open(asm, encoding="utf-8") as src:
            text = src.read()
        for reg in ("xmm2", "xmm3", "xmm4", "xmm5"):
            assert f"movsd {reg}, xmm0" in text, reg
        assert any(f"movsd xmm{dst}, xmm{src}" in text for dst in (0, 1) for src in range(2, 6))
    reject("invalid_escape", ":2:12: error: unknown escape sequence")
    reject("bad_read_position", ":2:12: error: use of undeclared variable")

    # 单看输出 30 不足以证明优化发生：乘法条数检验 DAG，共享结果后 @12 消失检验死写删除。
    raw_ir = ir("repeated_runtime", "--ir-raw")
    optimized_ir = ir("repeated_runtime", "--ir")
    assert raw_ir.count("(*,") == 2, raw_ir
    assert optimized_ir.count("(*,") == 1, optimized_ir

    assert "@12" in raw_ir and "@12" not in optimized_ir, optimized_ir

    reject("bad_initializer", "type mismatch")
    reject("redeclare", "redeclaration")
    for name in ("dead_div_input", "dead_div_zero"):
        assert "(/," in ir(name, "--ir"), name
    divzero_ir = ir("divzero", "--ir")
    assert "(/," in divzero_ir, f"division by zero was incorrectly folded: {divzero_ir}"
    reject("syntax_error", "expected")
    reject("lex_error", "illegal character")
    reject("overflow_literal", "outside signed 32-bit range")
    reject("direct_decl_control", "declaration must be inside a block")
    reject("direct_decl_else", "declaration must be inside a block")
    for args in ((COMPILER, os.path.join(ROOT, "examples", "basic.mc"), "--wat"),
                 (COMPILER, os.path.join(ROOT, "examples", "basic.mc"), "--asm"),
                 (COMPILER, os.path.join(ROOT, "examples", "basic.mc"), "--ir", "extra")):
        p = subprocess.run(args, cwd=ROOT, text=True, errors='replace', capture_output=True)
        assert p.returncode == 2, (args, p.returncode, p.stderr)
    p = subprocess.run([COMPILER], cwd=ROOT, text=True, errors='replace', capture_output=True)
    assert p.returncode == 2, p.stderr
    print("all tests passed (optimized/raw differential plus IR assertions)")
