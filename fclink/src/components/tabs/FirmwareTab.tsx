import { fmtBytes } from "../../api/fclink";
import type { OtaProgress } from "../../api/types";
import { useFirmware } from "../../hooks/useFirmware";
import { Icon } from "../ui/Icon";
import { Banner, SegBar } from "../ui/Pixel";

/** 规格里的六步；后端的 stage 映射到这里 */
const STEPS = ["选择", "设备确认", "上传", "校验", "重启", "完成"] as const;

function stepIndex(p: OtaProgress | null, hasFile: boolean): number {
  if (!p) return hasFile ? 0 : -1;
  switch (p.stage) {
    case "check":
      return 0;
    case "confirm":
      return 1;
    case "upload":
      // 进度到 100% 后，设备还在写入和校验
      return p.total > 0 && p.sent >= p.total ? 3 : 2;
    case "apply":
      return 3;
    case "reboot":
      return 4;
    case "done":
      return 5;
    default:
      return -1;
  }
}

export function FirmwareTab({ currentVersion, currentBuild }: { currentVersion: string; currentBuild: string }) {
  const f = useFirmware();
  const p = f.progress;
  const failed = p?.stage === "error" || !!f.error;
  const idx = stepIndex(p, !!f.fw);
  const ratio = p && p.total ? p.sent / p.total : 0;

  // 项目规定（docs/版本号规则.md）：每次烧录的版本号都要和设备上的不同
  const sameVersion = !!f.fw && f.fw.info.version !== "" && f.fw.info.version === currentVersion;
  return (
    <div className="tab-scroll">
      {/* 当前版本 → 镜像版本 */}
      <section className="card">
        <div className="card-title">
          <Icon name="chip" />
          <h3 className="grow">固件升级</h3>
          <button className="btn btn-small" onClick={f.choose} disabled={f.running}>
            <Icon name="save" />
            选择 fangcunos.bin…
          </button>
        </div>
        <div className="fw-compare">
          <div className="fw-side">
            <span className="muted">设备上</span>
            <span className="big-3">{currentVersion}</span>
            <span className="mono muted">build {currentBuild}</span>
          </div>
          <Icon name="arrow" size={48} />
          <div className={`fw-side ${f.fw ? "" : "dither-12"}`}>
            <span className="muted">镜像里</span>
            {f.fw ? (
              <>
                <span className="big-3">{f.fw.info.version || "（空）"}</span>
                <span className="mono muted">build {f.fw.build_id}</span>
              </>
            ) : (
              <span className="fw-empty">还没选择</span>
            )}
          </div>
        </div>
        {sameVersion && (
          <Banner kind="warn">
            镜像的版本号和设备上的相同（{currentVersion}），不能升级。项目规定每次烧录的版本号都要和上一个不同：请先改 fangcunos/CMakeLists.txt 里的 PROJECT_VER 再编译。
          </Banner>
        )}
        {f.fw && f.fw.build_id === currentBuild && <Banner kind="warn">镜像的 build 和设备上的相同，升级后固件不会变。</Banner>}
        {f.fw ? (
          <dl className="kv kv-tight">
            <dt>文件</dt><dd className="mono selectable">{f.fw.file_name}</dd>
            <dt>工程名</dt><dd className="mono">{f.fw.info.project_name}</dd>
            <dt>大小</dt><dd>{fmtBytes(f.fw.size)}（{f.fw.size} 字节，上限 3 MB）</dd>
            <dt>编译时间</dt><dd>{f.fw.info.date} {f.fw.info.time} · IDF {f.fw.info.idf_ver}</dd>
            <dt>SHA-256</dt><dd className="mono selectable break">{f.fw.sha256}</dd>
          </dl>
        ) : (
          <p className="muted">选择编译出来的 fangcunos.bin（ESP-IDF 应用镜像，工程名必须是 fangcunos）。版本以镜像头里的 esp_app_desc.version 为准。</p>
        )}
        {f.fw && (
          <div className="row">
            <button className="btn btn-primary" onClick={f.start} disabled={f.running || sameVersion}>
              <Icon name="upload" />
              {f.running ? "升级中…" : "开始升级"}
            </button>
            <span className="muted">设备需要在桌面、已解锁；电量低于 30% 时要先充电。升级时请勿关机。</span>
          </div>
        )}
      </section>

      {/* 步骤 + 大号分格进度条 */}
      {(f.running || p) && (
        <section className="card">
          <ol className="fw-steps">
            {STEPS.map((s, i) => {
              const done = i < idx || (p?.stage === "done" && i === idx);
              const cur = i === idx && p?.stage !== "done";
              return (
                <li key={s} className={`fw-step ${cur ? (failed ? "is-failed" : "is-current") : ""} ${done ? "is-done" : ""}`}>
                  {done ? <Icon name="ok" /> : cur && failed ? <Icon name="close" /> : <span className="step-no">{i + 1}</span>}
                  {s}
                </li>
              );
            })}
          </ol>
          {p?.stage === "upload" && (
            <>
              <SegBar value={ratio} cells={24} big label="上传进度" />
              <div className="row">
                <span className="big-2-num">{Math.floor(ratio * 100)}%</span>
                <span className="muted">
                  {fmtBytes(p.sent)} / {fmtBytes(p.total)}
                </span>
              </div>
            </>
          )}
          {p?.stage === "confirm" && <Banner kind="warn">{p.message}</Banner>}
          {p && p.stage !== "confirm" && p.stage !== "error" && p.stage !== "done" && <p className="muted">{p.message}</p>}
        </section>
      )}

      {f.result && (
        <Banner kind={f.result.changed ? "ok" : "warn"}>
          {f.result.changed
            ? `升级完成：${f.result.before_version} → ${f.result.after_version}（build ${f.result.before_build} → ${f.result.after_build}）`
            : f.result.after_build === f.result.before_build
              ? `设备已重新上线，但固件没有变（还是 ${f.result.after_version} / build ${f.result.after_build}）。可能升级失败或已自动退回原来的固件。`
              : `设备已重新上线，build 变了（${f.result.before_build} → ${f.result.after_build}），但版本是“${f.result.after_version}”，不是镜像里的“${f.result.expected_version}”。请检查设备上实际运行的固件。`}
        </Banner>
      )}
      {f.error && <Banner kind="error">升级失败：{f.error}</Banner>}
    </div>
  );
}
