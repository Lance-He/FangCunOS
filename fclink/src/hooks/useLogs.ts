import { useCallback, useEffect, useMemo, useRef, useState } from "react";
import { api, dialogs, errText, events } from "../api/fclink";
import type { LogLine } from "../api/types";

const MAX_LINES = 5000;

export type LogItem = { kind: "line"; line: LogLine } | { kind: "sep"; text: string; key: string };

export function fmtLine(l: LogLine): string {
  return `${(l.ms / 1000).toFixed(3).padStart(10)} ${l.level} ${l.tag}: ${l.text}`;
}

/** 实时日志：后端长轮询推送；可暂停、过滤、保存 */
export function useLogs() {
  const [items, setItems] = useState<LogItem[]>([]);
  const [paused, setPaused] = useState(false);
  const [filter, setFilter] = useState("");
  const [level, setLevel] = useState("V");
  const [error, setError] = useState<string | null>(null);
  const pausedRef = useRef(false);
  const held = useRef<LogItem[]>([]);
  const sepN = useRef(0);

  const push = useCallback((add: LogItem[]) => {
    setItems((old) => {
      const next = old.concat(add);
      return next.length > MAX_LINES ? next.slice(next.length - MAX_LINES) : next;
    });
  }, []);

  useEffect(() => {
    const un = events.logs((p) => {
      const add: LogItem[] = [];
      if (p.reset) add.push({ kind: "sep", text: "—— 设备重新连接（可能重启过），日志从头开始 ——", key: `s${sepN.current++}` });
      if (p.dropped > 0) add.push({ kind: "sep", text: `—— 有 ${p.dropped} 行已被设备的环形缓冲覆盖 ——`, key: `s${sepN.current++}` });
      for (const line of p.lines) add.push({ kind: "line", line });
      if (pausedRef.current) held.current.push(...add);
      else push(add);
    });
    return () => {
      un.then((f) => f());
    };
  }, [push]);

  const togglePause = useCallback(() => {
    pausedRef.current = !pausedRef.current;
    setPaused(pausedRef.current);
    if (!pausedRef.current && held.current.length) {
      push(held.current);
      held.current = [];
    }
  }, [push]);

  const order = "EWIDV";
  const visible = useMemo(() => {
    const f = filter.trim().toLowerCase();
    const maxLv = order.indexOf(level);
    return items.filter((it) => {
      if (it.kind === "sep") return !f;
      const lv = order.indexOf(it.line.level);
      if (lv > maxLv) return false;
      return !f || it.line.tag.toLowerCase().includes(f) || it.line.text.toLowerCase().includes(f);
    });
  }, [items, filter, level]);

  const save = useCallback(async () => {
    const path = await dialogs.saveFile("保存日志", "fangcunos-log.txt");
    if (!path) return;
    const text = visible.map((it) => (it.kind === "sep" ? it.text : fmtLine(it.line))).join("\n") + "\n";
    try {
      await api.saveText(path, text);
    } catch (e) {
      setError(errText(e));
    }
  }, [visible]);

  const saveEvents = useCallback(async (old: boolean) => {
    setError(null);
    try {
      const text = await api.eventsLog(old);
      const path = await dialogs.saveFile("保存事件日志", old ? "events.old.log" : "events.log");
      if (path) await api.saveText(path, text);
    } catch (e) {
      setError(errText(e));
    }
  }, []);

  const clear = useCallback(() => setItems([]), []);

  return { visible, total: items.length, paused, togglePause, filter, setFilter, level, setLevel, save, saveEvents, clear, error };
}
