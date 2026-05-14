#!/usr/bin/env python3
"""
订阅 TPX4:Image PV，实时显示热力图。
如果没有图形界面，则保存为 PNG 文件。
用法: python3 view_heatmap.py [--save]
"""
import sys
import time
import numpy as np
from p4p.client.thread import Context

PV_IMAGE = "TPX4:Image"

def fetch_image(ctx, timeout=5):
    """获取热力图数据，返回 (uniqueId, data_array, shape_list)"""
    val = ctx.get(PV_IMAGE, timeout=timeout)
    uid = val.get("uniqueId", 0)

    dims = val.get("dimension", [])
    shape = [d["size"] for d in dims]

    value_union = val.get("value", None)
    if value_union is None:
        return uid, None, shape

    data = None
    for field_name in ["doubleValue", "floatValue", "intValue", "uintValue",
                       "shortValue", "ushortValue", "byteValue", "ubyteValue",
                       "longValue", "ulongValue"]:
        try:
            arr = value_union[field_name]
            if arr is not None and len(arr) > 0:
                data = np.array(arr, dtype=np.float64)
                break
        except (KeyError, TypeError):
            continue

    return uid, data, shape

def main():
    save_mode = "--save" in sys.argv
    ctx = Context("pva")

    print(f"[view_heatmap] 等待 {PV_IMAGE} 数据...")

    # 轮询直到拿到有效数据
    for attempt in range(60):
        try:
            uid, data, shape = fetch_image(ctx, timeout=3)
            if data is not None and len(data) > 0:
                print(f"[view_heatmap] 获取到帧 {uid}, shape={shape}, "
                      f"数据量={len(data)}, 非零={np.count_nonzero(data)}")
                break
        except Exception:
            pass
        sys.stdout.write(".")
        sys.stdout.flush()
        time.sleep(1)
    else:
        print("\n超时，未获取到有效数据。")
        ctx.close()
        return

    import matplotlib
    if save_mode:
        matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    if len(shape) == 2:
        rows, cols = shape
        img = data.reshape(rows, cols)
        print(f"[view_heatmap] 2D 热力图: {rows}×{cols}")
        print(f"  总计数: {img.sum():.0f}")
        print(f"  非零像素: {np.count_nonzero(img)}")
        print(f"  最大值: {img.max():.0f}")

        # 按行求和看条纹分布
        row_sum = img.sum(axis=1)
        print(f"\n  行投影 (每64行的平均计数):")
        for i in range(0, rows, 64):
            end = min(i + 64, rows)
            avg = row_sum[i:end].mean()
            bar = "█" * int(avg / max(row_sum.max(), 1) * 40)
            print(f"    Row {i:4d}-{end-1:4d}: {avg:8.1f} {bar}")

        fig, axes = plt.subplots(1, 2, figsize=(16, 8),
                                 gridspec_kw={"width_ratios": [4, 1]})

        # 热力图
        im = axes[0].imshow(img, aspect="auto", origin="lower",
                            cmap="hot", interpolation="nearest")
        axes[0].set_title(f"TPX4 热力图 (帧 {uid})")
        axes[0].set_xlabel("Col")
        axes[0].set_ylabel("Row")
        plt.colorbar(im, ax=axes[0], label="计数")

        # 行投影
        axes[1].plot(row_sum, np.arange(rows))
        axes[1].set_title("行投影")
        axes[1].set_xlabel("计数")
        axes[1].set_ylabel("Row")
        axes[1].set_ylim(0, rows)

    elif len(shape) == 1:
        bins = shape[0]
        print(f"[view_heatmap] 1D 直方图: {bins} bins")
        fig, ax = plt.subplots(figsize=(12, 6))
        ax.plot(data)
        ax.set_title(f"TPX4 1D 直方图 (帧 {uid})")
        ax.set_xlabel("Bin")
        ax.set_ylabel("计数")
    else:
        print(f"[view_heatmap] 未知维度: {shape}")
        ctx.close()
        return

    plt.tight_layout()
    if save_mode:
        out = "/tmp/tpx4_heatmap.png"
        plt.savefig(out, dpi=150)
        print(f"\n已保存到 {out}")
    else:
        plt.show()

    ctx.close()

if __name__ == "__main__":
    main()
