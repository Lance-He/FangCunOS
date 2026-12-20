import { useCallback, useEffect, useState } from "react";
import { api, errCode, errText, events } from "../api/picolink";
import type { Connected, DeviceEntry, LinkStatus } from "../api/types";

export type Page =
  | { kind: "devices" }
  | { kind: "pair"; device: DeviceEntry }
  | { kind: "main"; conn: Connected };

/** 页面切换 + 当前连接 + 连接状态（断线重连提示） */
export function useSession() {
  const [page, setPage] = useState<Page>({ kind: "devices" });
  const [link, setLink] = useState<LinkStatus | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);
  /** 设备列表页上的提示（例如空闲自动断开） */
  const [notice, setNotice] = useState<string | null>(null);

  useEffect(() => {
    const un = events.link((s) => setLink(s));
    return () => {
      un.then((f) => f());
    };
  }, []);

  // 令牌失效：回到配对页
  useEffect(() => {
    if (link?.state === "unauthorized" && page.kind === "main") {
      const c = page.conn;
      setError(link.message);
      setPage({
        kind: "pair",
        device: {
          device_id: c.device_id, name: c.name, host: link.host, port: link.port,
          os_version: c.hello.os_version, build: c.hello.build, model: c.hello.model,
          proto: c.hello.proto, too_new: false, has_token: false, online: true, manual: false,
        },
      });
    }
  }, [link, page]);

  const open = useCallback(async (d: DeviceEntry) => {
    setError(null);
    setNotice(null);
    if (d.too_new) {
      setError("这台设备的协议版本比 PicoLink 新，请更新 PicoLink");
      return;
    }
    if (!d.has_token) {
      setPage({ kind: "pair", device: d });
      return;
    }
    setBusy(true);
    try {
      const conn = await api.connect(d.device_id);
      setLink(null);
      setPage({ kind: "main", conn });
    } catch (e) {
      if (errCode(e) === "unauthorized") setPage({ kind: "pair", device: { ...d, has_token: false } });
      setError(errText(e));
    } finally {
      setBusy(false);
    }
  }, []);

  const close = useCallback(async () => {
    await api.disconnect().catch(() => {});
    setLink(null);
    setPage({ kind: "devices" });
  }, []);

  /** 空闲到时间：断开，回设备列表，留一条提示；不自动重连，令牌保留 */
  const idleClose = useCallback(
    async (minutes: number) => {
      await close();
      setNotice(`空闲超过 ${minutes} 分钟，已自动断开`);
    },
    [close],
  );

  const back = useCallback(() => {
    setError(null);
    setPage({ kind: "devices" });
  }, []);

  return { page, link, busy, error, setError, notice, setNotice, open, close, idleClose, back };
}
