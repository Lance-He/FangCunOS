import { useCallback, useEffect, useRef, useState } from "react";
import { api, dialogs, errText, events } from "../api/picolink";
import { beginBusy } from "../session/idle";
import type { AppPackageSummary, AppProgress, AppsList } from "../api/types";

/** 图标（96x96，0..15 灰度 base64）→ data URL */
function iconUrl(b64: string): string {
  const bin = atob(b64);
  const c = document.createElement("canvas");
  c.width = 96;
  c.height = 96;
  const ctx = c.getContext("2d")!;
  const img = ctx.createImageData(96, 96);
  for (let i = 0; i < 9216; i++) {
    const g = bin.charCodeAt(i) * 17;
    img.data.set([g, g, g, 255], i * 4);
  }
  ctx.putImageData(img, 0, 0);
  return c.toDataURL();
}

/** 列表每隔多久自动刷新一次（看“运行中”有没有变：用户可能在设备上退出了 APP） */
const POLL_MS = 5000;

export function useApps() {
  const [list, setList] = useState<AppsList | null>(null);
  const [icons, setIcons] = useState<Record<string, string>>({});
  const [error, setError] = useState<string | null>(null);
  /** warn=true：装上了但这版固件跑不了（commit 回 runnable=false），用警告样式显示 */
  const [notice, setNotice] = useState<{ text: string; warn: boolean } | null>(null);
  const [pending, setPending] = useState<{ path: string; summary: AppPackageSummary } | null>(null);
  const [progress, setProgress] = useState<AppProgress | null>(null);
  const [working, setWorking] = useState(false);
  const iconAsked = useRef(new Set<string>());

  const refresh = useCallback(async () => {
    try {
      const l = await api.apps();
      setList(l);
      setError(null);
      for (const a of l.apps) {
        if (!a.has_icon || iconAsked.current.has(a.dir)) continue;
        iconAsked.current.add(a.dir);
        api
          .appIcon(a.dir)
          .then((b) => {
            if (b) setIcons((m) => ({ ...m, [a.dir]: iconUrl(b) }));
          })
          .catch(() => iconAsked.current.delete(a.dir));
      }
    } catch (e) {
      setError(errText(e));
    }
  }, []);

  useEffect(() => {
    refresh();
    const un = events.appProgress(setProgress);
    return () => {
      un.then((f) => f());
    };
  }, [refresh]);

  // 定时刷新（操作进行中不刷，免得和操作结果打架）
  useEffect(() => {
    if (working) return;
    const t = window.setInterval(refresh, POLL_MS);
    return () => window.clearInterval(t);
  }, [refresh, working]);

  /** 设备支持 M5 的启动、停止、重新启用（固件 0.5.0 起）。
   *  顶层 running 旧固件也有（协议 v1 就有），所以看每个应用有没有 0.5.0 新加的 disabled 字段；
   *  卡上没有应用时判断不了，也用不上这些按钮。 */
  const manageable = list != null && list.apps.some((a) => a.disabled !== undefined);

  const choose = useCallback(async (kind: "folder" | "zip") => {
    setError(null);
    setNotice(null);
    const path = kind === "folder"
      ? await dialogs.pickFolder("选择 APP 文件夹（里面有 manifest.json）")
      : await dialogs.pickFile("选择 APP 压缩包", "ZIP", ["zip"]);
    if (!path) return;
    try {
      setPending({ path, summary: await api.inspectApp(path) });
      // 新装的 APP 图标可能变了，重新取
      iconAsked.current.clear();
    } catch (e) {
      setError(errText(e));
    }
  }, []);

  const install = useCallback(async () => {
    if (!pending) return;
    setWorking(true);
    setError(null);
    const endBusy = beginBusy(); // 安装期间不算空闲
    try {
      const r = await api.installApp(pending.path);
      setNotice(
        r.runnable
          ? { text: `已安装 ${pending.summary.name}`, warn: false }
          : { text: `已安装 ${pending.summary.name}，但这版固件不能运行它：${r.reason || "设备没有说明原因"}`, warn: true },
      );
      setPending(null);
    } catch (e) {
      setError(`安装失败：${errText(e)}`);
    } finally {
      endBusy();
      setWorking(false);
      setProgress(null);
      refresh();
    }
  }, [pending, refresh]);

  /** 跑一个操作：期间按钮不可用，结束后刷新列表；成功时显示 ok 文字，失败时显示 fail 前缀 + 原因 */
  const run = useCallback(
    async (op: () => Promise<string>, fail: string) => {
      setWorking(true);
      setError(null);
      setNotice(null);
      try {
        setNotice({ text: await op(), warn: false });
      } catch (e) {
        setError(`${fail}：${errText(e)}`);
      } finally {
        setWorking(false);
        refresh();
      }
    },
    [refresh],
  );

  /** 卸载前的确认由界面负责（像素风格的确认框），这里直接执行。withData：同时删除数据目录（M5） */
  const uninstall = useCallback(
    (dir: string, name: string, withData: boolean) =>
      run(async () => {
        const endBusy = beginBusy(); // 卸载期间不算空闲
        try {
          await api.uninstallApp(dir, withData);
        } finally {
          endBusy();
        }
        // 删掉缓存的图标，同名 APP 重新装上时再取
        iconAsked.current.delete(dir);
        return withData ? `已卸载 ${name}，并删除了它的数据` : `已卸载 ${name}`;
      }, "卸载失败"),
    [run],
  );

  /** 启动（返回时设备上已经在运行） */
  const launch = useCallback(
    (dir: string, name: string) =>
      run(async () => {
        await api.launchApp(dir);
        return `已在设备上启动 ${name}`;
      }, "启动失败"),
    [run],
  );

  const stop = useCallback(
    (name: string) =>
      run(async () => ((await api.stopApp()) ? `已停止 ${name}` : "设备上没有正在运行的 APP"), "停止失败"),
    [run],
  );

  /** 重新启用：崩溃计数归零，不会立刻启动 */
  const enable = useCallback(
    (dir: string, name: string) =>
      run(async () => {
        await api.enableApp(dir);
        return `已重新启用 ${name}（不会自动启动）`;
      }, "重新启用失败"),
    [run],
  );

  return {
    list,
    icons,
    error,
    notice,
    pending,
    setPending,
    progress,
    working,
    manageable,
    refresh,
    choose,
    install,
    uninstall,
    launch,
    stop,
    enable,
  };
}
