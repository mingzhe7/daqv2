#!/usr/bin/env python3
"""
通过 PVA 发送命令启动模拟采集，然后订阅热力图 PV 并显示。

使用方法:
  1. 先手动启动 IOC
  2. python3 scripts/sim_test.py
"""
import sys
import time
import numpy as np
from p4p.client.thread import Context

PV_CONTROL = "TPX4:Control"
PV_IMAGE   = "TPX4:Image"

def send_command(ctx, cmd, timeout=30):
    print(f"  → {cmd} ... ", end="", flush=True)
    try:
        ctx.put(PV_CONTROL, {"Request": cmd}, timeout=timeout)
        print("OK")
    except Exception:
        print("超时(命令可能仍在执行)")
    time.sleep(1)

def main():
    ctx = Context("pva")

    # 确认 PV 可达
    print("[1] 检查 PV 连接...")
    try:
        ctx.get(PV_IMAGE, timeout=5)
        print(f"  ✓ {PV_IMAGE} 可达")
    except Exception:
        print(f"  ✗ {PV_IMAGE} 不可达，请先启动 IOC")
        ctx.close()
        return

    # 发送命令
    print("[2] 发送命令...")
    send_command(ctx, "simctrl=enable")
    send_command(ctx, "runctrl=start")
    time.sleep(3)

    # 轮询数据
    print("[3] 轮询热力图数据 (Ctrl+C 停止)...")
    saved = False
    try:
        while True:
            try:
                img = np.array(ctx.get(PV_IMAGE, timeout=3))
                if img.size > 0 and img.sum() > 0:
                    print(f"  帧 | shape={img.shape} | 总计数={img.sum():.0f} | "
                          f"非零={np.count_nonzero(img)} | 最大={img.max():.0f}")

                    if not saved and img.ndim == 2:
                        saved = True
                        try:
                            import matplotlib
                            matplotlib.use("Agg")
                            import matplotlib.pyplot as plt

                            rows, cols = img.shape
                            fig, axes = plt.subplots(1, 2, figsize=(16, 8),
                                                     gridspec_kw={"width_ratios": [4, 1]})
                            im = axes[0].imshow(img, aspect="auto", origin="lower",
                                               cmap="hot", interpolation="nearest")
                            axes[0].set_title(f"TPX4 Heatmap ({rows}x{cols})")
                            axes[0].set_xlabel("Col")
                            axes[0].set_ylabel("Row")
                            plt.colorbar(im, ax=axes[0], label="Counts")

                            row_sum = img.sum(axis=1)
                            axes[1].plot(row_sum, np.arange(rows))
                            axes[1].set_title("Row Projection")
                            axes[1].set_xlabel("Counts")
                            axes[1].set_ylim(0, rows)

                            plt.tight_layout()
                            plt.savefig("/tmp/tpx4_heatmap.png", dpi=150)
                            plt.close()
                            print(f"  ★ 已保存 /tmp/tpx4_heatmap.png")
                        except Exception as e:
                            print(f"  (保存失败: {e})")
                else:
                    sys.stdout.write(".")
                    sys.stdout.flush()
            except Exception:
                sys.stdout.write("x")
                sys.stdout.flush()
            time.sleep(1)
    except KeyboardInterrupt:
        print("\n[4] 停止...")
        send_command(ctx, "runctrl=stop", timeout=5)

    ctx.close()
    print("完成。")

if __name__ == "__main__":
    main()
