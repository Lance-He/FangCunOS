import { PicoScreen } from "./PicoBody";
import { Icon } from "./ui/Icon";

/** 没连接时屏幕区的像素画待机画面（代替镜像） */
export function IdleScreen() {
  return (
    <PicoScreen>
      <div className="idle-screen">
        <div className="idle-top">
          <span>PicoLink</span>
          <span className="mono">待机</span>
        </div>
        <div className="idle-mid">
          <span className="idle-logo">
            <Icon name="logo" size={96} />
          </span>
          <span className="big-3">PicoLink</span>
          <span className="idle-hint">
            选择右侧的设备
            <Icon name="arrow" size={32} />
          </span>
        </div>
        <div className="idle-foot dither-12" />
      </div>
    </PicoScreen>
  );
}

/** 配对时屏幕区的提示：配对码只在真机屏幕上显示 */
export function PairScreen({ waiting, name }: { waiting: boolean; name: string }) {
  return (
    <PicoScreen>
      <div className="idle-screen">
        <div className="idle-top">
          <span>配对 · {name}</span>
        </div>
        <div className="idle-mid">
          <span className="idle-logo">
            <Icon name={waiting ? "lock" : "pc"} size={96} />
          </span>
          {waiting ? (
            <>
              <span className="idle-title">请看真机屏幕上的配对码</span>
              <span className="idle-code" aria-hidden>
                {Array.from({ length: 6 }, (_, i) => (
                  <i key={i} />
                ))}
              </span>
              <span className="muted">这里不会显示配对码</span>
            </>
          ) : (
            <>
              <span className="idle-title">设备回到桌面并解锁</span>
              <span className="idle-hint">
                再点右侧“开始配对”
                <Icon name="arrow" size={32} />
              </span>
            </>
          )}
        </div>
        <div className="idle-foot dither-12" />
      </div>
    </PicoScreen>
  );
}
