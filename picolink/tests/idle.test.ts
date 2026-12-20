// 空闲自动断开的计时逻辑测试（M5 规格 §8.1）。
// 运行：npm test（node 自带的测试框架，--experimental-strip-types 直接跑 TypeScript，不用装别的包）。
import { strict as assert } from "node:assert";
import { test } from "node:test";
import { beginBusy, IDLE_CHOICES, IDLE_DEFAULT, IDLE_WARN_MS, IdleTimer, isBusy, isIdleMinutes, onBusyChange } from "../src/session/idle.ts";

const MIN = 60_000;

test("设置项：关闭、5、10、30、60 分钟，默认 10", () => {
  assert.deepEqual([...IDLE_CHOICES], [0, 5, 10, 30, 60]);
  assert.equal(IDLE_DEFAULT, 10);
  assert.ok(isIdleMinutes(30));
  assert.ok(!isIdleMinutes(15));
  assert.ok(!isIdleMinutes("10"));
});

test("到时间断开，而且只报一次", () => {
  const t = new IdleTimer(10, 0);
  assert.equal(t.check(10 * MIN - 1).kind, "warn");
  assert.equal(t.check(10 * MIN).kind, "expire");
  assert.equal(t.check(10 * MIN + 1000).kind, "done");
  t.activity(11 * MIN); // 报过以后的操作不会让它复活
  assert.equal(t.check(30 * MIN).kind, "done");
});

test("断开前 30 秒提醒，之前只是计时", () => {
  const t = new IdleTimer(5, 0);
  const before = t.check(5 * MIN - IDLE_WARN_MS - 1);
  assert.equal(before.kind, "counting");
  const w = t.check(5 * MIN - IDLE_WARN_MS);
  assert.equal(w.kind, "warn");
  assert.equal(w.kind === "warn" && w.leftMs, IDLE_WARN_MS);
});

test("操作后从头计时；提醒期间动一下也取消", () => {
  const t = new IdleTimer(10, 0);
  t.activity(9 * MIN);
  assert.equal(t.check(18 * MIN).kind, "counting");
  assert.equal(t.check(19 * MIN - 1).kind, "warn");
  t.activity(19 * MIN - 1); // 提醒中动了鼠标
  assert.equal(t.check(19 * MIN).kind, "counting");
  assert.equal(t.check(29 * MIN - 2).kind, "warn");
  assert.equal(t.check(29 * MIN - 1).kind, "expire"); // 最后一次操作后整 10 分钟
});

test("忙时暂停，忙完从头计时", () => {
  const t = new IdleTimer(5, 0);
  t.setBusy(true, 1 * MIN);
  assert.equal(t.check(60 * MIN).kind, "busy"); // 升级一个小时也不断开
  t.setBusy(false, 60 * MIN);
  assert.equal(t.check(60 * MIN + 4 * MIN).kind, "counting");
  assert.equal(t.check(65 * MIN).kind, "expire");
});

test("设置为关闭时不断开", () => {
  const t = new IdleTimer(0, 0);
  for (const now of [MIN, 60 * MIN, 24 * 60 * MIN]) assert.equal(t.check(now).kind, "off");
});

test("改设置从现在起重新计时；改成关闭立刻停", () => {
  const t = new IdleTimer(10, 0);
  t.setMinutes(5, 8 * MIN);
  assert.equal(t.check(12 * MIN).kind, "counting");
  assert.equal(t.check(13 * MIN).kind, "expire");
  const u = new IdleTimer(10, 0);
  u.setMinutes(0, 9 * MIN);
  assert.equal(u.check(100 * MIN).kind, "off");
});

test("全局忙计数：多个操作叠加，结束函数重复调用无害", () => {
  const seen: boolean[] = [];
  const off = onBusyChange((b) => seen.push(b));
  assert.ok(!isBusy());
  const a = beginBusy();
  const b = beginBusy();
  assert.ok(isBusy());
  a();
  a(); // 第二次不算
  assert.ok(isBusy());
  b();
  assert.ok(!isBusy());
  assert.deepEqual(seen, [true, false]);
  off();
  beginBusy()();
  assert.deepEqual(seen, [true, false]); // 退订后不再通知
});
