#!/usr/bin/env python3
"""Local browser UI for the MiniC command-line compiler."""
import json
import os
import subprocess
import tempfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import unquote

ROOT = Path(__file__).resolve().parent
COMPILER = ROOT / ("minic.exe" if os.name == "nt" else "minic")
HTML = ROOT / "visualizer.html"


def run(args, input_text=None, cwd=ROOT):
    return subprocess.run(args, cwd=cwd, input=input_text, text=True,
                          encoding="utf-8", errors="replace", capture_output=True)


class Handler(BaseHTTPRequestHandler):
    def reply(self, status, body, kind="application/json; charset=utf-8"):
        data = body if isinstance(body, bytes) else (json.dumps(body, ensure_ascii=False).encode("utf-8") if isinstance(body, (dict, list)) else body.encode("utf-8"))
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if self.path == "/":
            self.reply(200, HTML.read_bytes(), "text/html; charset=utf-8")
        elif self.path == "/examples":
            names = sorted(p.stem for p in (ROOT / "examples").glob("*.mc"))
            self.reply(200, json.dumps(names, ensure_ascii=False))
        elif self.path.startswith("/example/"):
            name = unquote(self.path[len("/example/"):])
            path = (ROOT / "examples" / (name + ".mc")).resolve()
            if path.parent != (ROOT / "examples").resolve() or not path.is_file():
                self.reply(404, "example not found", "text/plain; charset=utf-8")
            else:
                self.reply(200, path.read_bytes(), "text/plain; charset=utf-8")
        else:
            self.reply(404, "not found", "text/plain; charset=utf-8")

    def do_POST(self):
        if self.path != "/compile":
            self.reply(404, {"ok": False, "error": "unknown endpoint"})
            return
        try:
            length = int(self.headers.get("Content-Length", "0"))
            request = json.loads(self.rfile.read(length).decode("utf-8"))
            source = request.get("source", "")
            stdin = request.get("stdin", "")
            raw_run = bool(request.get("run_raw"))
            # 每次请求使用独立工作目录，同名 input.mc 和 output.s 不会覆盖另一个请求的文件。
            with tempfile.TemporaryDirectory(prefix="minic-viz-") as td:
                td = Path(td)
                mc, asm, exe = td / "input.mc", td / "output.s", td / "program.exe"
                mc.write_text(source, encoding="utf-8")
                def compiler(*args):
                    return run([str(COMPILER), str(mc), *args], cwd=td)
                # 同一份源码分别调用命令行接口，获取可对照的真实输出。raw_run 只选择最终运行的汇编版本。
                tokens = compiler("--tokens")
                if tokens.returncode:
                    raise RuntimeError(tokens.stderr.strip() or tokens.stdout.strip())
                raw = compiler("--ir-raw")
                if raw.returncode:
                    raise RuntimeError(raw.stderr.strip() or raw.stdout.strip())
                optimized = compiler("--ir")
                if optimized.returncode:
                    raise RuntimeError(optimized.stderr.strip() or optimized.stdout.strip())
                mode = "--asm-raw" if raw_run else "--asm"
                assembled = compiler(mode, str(asm))
                if assembled.returncode:
                    raise RuntimeError(assembled.stderr.strip() or assembled.stdout.strip())
                asm_text = asm.read_text(encoding="utf-8", errors="replace")
                linked = False
                output = "未找到 gcc，已跳过汇编链接和运行。"
                # 输入到这里已经是汇编，而不是 MiniC。链接成功后才把页面输入传给生成的程序。
                gcc = run(["gcc", str(asm), "-o", str(exe)], cwd=td)
                if gcc.returncode == 0:
                    linked = True
                    execution = run([str(exe)], input_text=stdin, cwd=td)
                    output = execution.stdout
                    if execution.returncode:
                        output += execution.stderr + f"\n程序退出码：{execution.returncode}"
                payload = {
                    "ok": True, "tokens": tokens.stdout,
                    "raw_ir": raw.stdout, "ir": optimized.stdout,
                    "raw_count": len([x for x in raw.stdout.splitlines() if x.strip()]),
                    "opt_count": len([x for x in optimized.stdout.splitlines() if x.strip()]),
                    "asm": asm_text, "linked": linked, "run_output": output,
                }
                self.reply(200, payload)
        except Exception as exc:
            self.reply(400, {"ok": False, "error": str(exc)})

    def log_message(self, fmt, *args):
        print("%s - %s" % (self.address_string(), fmt % args))


if __name__ == "__main__":
    if not COMPILER.is_file():
        raise SystemExit(f"compiler not found: {COMPILER}; build minic.exe first")
    server = ThreadingHTTPServer(("127.0.0.1", 8765), Handler)
    print("MiniC visualizer: http://127.0.0.1:8765")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nStopped.")
    finally:
        server.server_close()
