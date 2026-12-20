/** 底部状态行（24 px）：每一项是一个短字符串，用“·”隔开；warn 不为空时整行换成反色的提醒 */
export function StatusBar({ items, warn }: { items: (string | null | undefined | false)[]; warn?: string | null }) {
  if (warn) {
    return (
      <footer className="statusbar is-warn" role="status">
        <span className="sb-item">{warn}</span>
      </footer>
    );
  }
  const shown = items.filter((x): x is string => !!x);
  return (
    <footer className="statusbar">
      {shown.map((t, i) => (
        <span key={i} className="sb-item">
          {i > 0 && <span className="sb-sep">·</span>}
          {t}
        </span>
      ))}
    </footer>
  );
}
