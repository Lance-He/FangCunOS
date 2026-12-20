"""windows-gnu 构建用：把锁定版本的 webview2-com-sys 自带的 WebView2Loader.dll 复制到
src-tauri/gnu-runtime/，由 tauri.gnu.conf.json 作为资源打进安装包（MSVC 构建是静态链接，不需要）。"""
import json, os, shutil, subprocess, sys

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src-tauri")
meta = json.loads(subprocess.check_output(["cargo", "metadata", "--format-version", "1"], cwd=root))
pkgs = [p for p in meta["packages"] if p["name"] == "webview2-com-sys"]
if not pkgs:
    sys.exit("找不到 webview2-com-sys")
src = os.path.join(os.path.dirname(pkgs[0]["manifest_path"]), "x64", "WebView2Loader.dll")
dst_dir = os.path.join(root, "gnu-runtime")
os.makedirs(dst_dir, exist_ok=True)
shutil.copy2(src, os.path.join(dst_dir, "WebView2Loader.dll"))
print("已复制", src, "->", dst_dir)
