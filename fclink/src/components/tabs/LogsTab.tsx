import { useEffect, useRef } from "react";
import { useLogs } from "../../hooks/useLogs";
import { Icon } from "../ui/Icon";
import { Banner } from "../ui/Pixel";

const LEVELS: { v: string; text: string }[] = [
  { v: "E", text: "仅错误" },
  { v: "W", text: "警告以上" },
  { v: "I", text: "信息以上" },
  { v: "D", text: "调试以上" },
  { v: "V", text: "全部" },
];

/** 日志：像终端；每行左边是级别方块（E 全黑、W 网点、I 空框、D/V 虚框） */
export function LogsTab() {
  const l = useLogs();
  const box = useRef<HTMLDivElement | null>(null);
  const stick = useRef(true);

  // 在底部时自动跟随滚动
  useEffect(() => {
    const el = box.current;
    if (el && stick.current && !l.paused) el.scrollTop = el.scrollHeight;
  }, [l.visible, l.paused]);

  return (
    <>
      <div className="log-toolbar">
        <button className={`btn ${l.paused ? "is-on" : ""}`} onClick={l.togglePause} title={l.paused ? "继续接收" : "暂停显示（新日志先存着）"}>
          <Icon name={l.paused ? "play" : "pause"} />
          {l.paused ? "继续" : "暂停"}
        </button>
        <input className="input grow" placeholder="过滤（标签或内容）" value={l.filter} onChange={(e) => l.setFilter(e.target.value)} />
        <div className="seg" title="最低显示到哪一级">
          {LEVELS.map((x) => (
            <button key={x.v} className={`btn btn-small ${l.level === x.v ? "is-on" : ""}`} onClick={() => l.setLevel(x.v)}>
              {x.text}
            </button>
          ))}
        </div>
      </div>
      <div className="log-toolbar">
        <span className="muted grow">
          显示 {l.visible.length} / 共 {l.total} 行{l.paused && "（已暂停，新日志先存着）"}
        </span>
        <button className="btn btn-small" onClick={l.clear}>
          <Icon name="trash" />
          清空
        </button>
        <button className="btn btn-small" onClick={l.save}>
          <Icon name="save" />
          保存…
        </button>
        <button className="btn btn-small" onClick={() => l.saveEvents(false)}>
          <Icon name="download" />
          事件日志
        </button>
        <button className="btn btn-small" onClick={() => l.saveEvents(true)}>
          <Icon name="download" />
          旧事件日志
        </button>
      </div>
      {l.error && <Banner kind="error">{l.error}</Banner>}
      <div
        className="log-view selectable"
        ref={box}
        onScroll={(e) => {
          const el = e.currentTarget;
          stick.current = el.scrollHeight - el.scrollTop - el.clientHeight < 30;
        }}
      >
        {l.visible.length === 0 && <div className="muted">还没有日志。</div>}
        {l.visible.map((it) =>
          it.kind === "sep" ? (
            <div key={it.key} className="log-sep">
              {it.text}
            </div>
          ) : (
            <div key={it.line.seq + ":" + it.line.ms} className="log-line">
              <i className={`lv lv-${it.line.level}`}>{it.line.level}</i>
              <span className="log-ms">{(it.line.ms / 1000).toFixed(3).padStart(10)}</span>
              <span className="log-tag">{it.line.tag}</span>
              <span className="log-text">{it.line.text}</span>
            </div>
          ),
        )}
      </div>
    </>
  );
}
