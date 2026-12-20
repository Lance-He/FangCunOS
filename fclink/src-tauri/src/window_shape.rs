//! 异形窗口：按前端给的矩形列表设置窗口区域。
//!
//! 形状只在前端定义一次（`src/device/pico_shape.ts`）：前端用同一份参数画机身和面板，
//! 也用它算出“所有不透明像素”的矩形列表（阶梯边角正好是矩形拼起来的），换算成物理像素后传到这里。
//!
//! Windows 下用 `SetWindowRgn`：区域以外的部分不属于这个窗口，系统做命中测试时直接落到后面的程序上，
//! 所以点击天然穿透，不用轮询光标，也不会有延迟；区域外也不会被绘制。
//! 其他平台暂时什么都不做（macOS 以后再补）。

/// rects：`[x, y, w, h]`，客户区坐标，物理像素。空列表表示取消区域（恢复成整个矩形）。
#[tauri::command]
pub fn set_window_shape(window: tauri::WebviewWindow, rects: Vec<[i32; 4]>) -> Result<(), String> {
    imp::apply(&window, &rects)
}

#[cfg(windows)]
mod imp {
    use std::ffi::c_void;

    type Handle = *mut c_void;

    #[repr(C)]
    struct Rect {
        left: i32,
        top: i32,
        right: i32,
        bottom: i32,
    }

    #[repr(C)]
    struct Point {
        x: i32,
        y: i32,
    }

    const RGN_OR: i32 = 2;
    const ERROR: i32 = 0;

    #[link(name = "gdi32")]
    extern "system" {
        fn CreateRectRgn(x1: i32, y1: i32, x2: i32, y2: i32) -> Handle;
        fn CombineRgn(dst: Handle, src1: Handle, src2: Handle, mode: i32) -> i32;
        fn DeleteObject(obj: Handle) -> i32;
    }

    #[link(name = "user32")]
    extern "system" {
        fn SetWindowRgn(hwnd: Handle, rgn: Handle, redraw: i32) -> i32;
        fn GetWindowRect(hwnd: Handle, rect: *mut Rect) -> i32;
        fn ClientToScreen(hwnd: Handle, pt: *mut Point) -> i32;
    }

    pub fn apply(window: &tauri::WebviewWindow, rects: &[[i32; 4]]) -> Result<(), String> {
        let hwnd = window.hwnd().map_err(|e| format!("取不到窗口句柄：{e}"))?.0 as Handle;
        if rects.iter().any(|r| r[2] < 0 || r[3] < 0) {
            return Err("窗口形状里有负的宽或高".into());
        }
        // SAFETY: 句柄来自 Tauri，窗口在命令执行期间存在；区域句柄在交给 SetWindowRgn 之前由这里负责释放。
        unsafe {
            if rects.is_empty() {
                // 传空区域 = 取消窗口区域
                SetWindowRgn(hwnd, std::ptr::null_mut(), 1);
                return Ok(());
            }
            // 窗口区域用“窗口坐标”（从窗口左上角算，含非客户区）。无边框窗口两者一般相同，这里仍按实际偏移换算。
            let mut wr = Rect { left: 0, top: 0, right: 0, bottom: 0 };
            let mut origin = Point { x: 0, y: 0 };
            if GetWindowRect(hwnd, &mut wr) == 0 || ClientToScreen(hwnd, &mut origin) == 0 {
                return Err("取不到窗口位置".into());
            }
            let (dx, dy) = (origin.x - wr.left, origin.y - wr.top);

            let all = CreateRectRgn(0, 0, 0, 0);
            if all.is_null() {
                return Err("创建窗口区域失败".into());
            }
            for r in rects {
                let one = CreateRectRgn(r[0] + dx, r[1] + dy, r[0] + r[2] + dx, r[1] + r[3] + dy);
                if one.is_null() {
                    DeleteObject(all);
                    return Err("创建窗口区域失败".into());
                }
                let ok = CombineRgn(all, all, one, RGN_OR);
                DeleteObject(one);
                if ok == ERROR {
                    DeleteObject(all);
                    return Err("合并窗口区域失败".into());
                }
            }
            // 成功后区域归系统所有，不能再释放
            if SetWindowRgn(hwnd, all, 1) == 0 {
                DeleteObject(all);
                return Err("设置窗口区域失败".into());
            }
        }
        Ok(())
    }
}

#[cfg(not(windows))]
mod imp {
    pub fn apply(_window: &tauri::WebviewWindow, _rects: &[[i32; 4]]) -> Result<(), String> {
        // TODO(macOS)：用透明窗口 + 按形状切换 set_ignore_cursor_events 实现穿透
        Ok(())
    }
}
