# -*- coding: utf-8 -*-
"""抓取自检串口输出，默认写到脚本同目录的 selftest_capture_latest.txt。

用法:
    python capture_selftest.py [-p COM4] [-o 输出文件]
端口也可用环境变量 TACT_PORT 指定。
"""
import argparse
import io
import os
import sys
import time

import serial

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    ap = argparse.ArgumentParser(description="Capture TactUI selftest output from serial.")
    ap.add_argument("-p", "--port", default=os.environ.get("TACT_PORT", "COM4"),
                    help="serial port; defaults to env TACT_PORT, else COM4")
    ap.add_argument("-o", "--out", default=os.path.join(HERE, "selftest_capture_latest.txt"),
                    help="output file; defaults to selftest_capture_latest.txt next to this script")
    args = ap.parse_args()

    s = serial.Serial(args.port, 115200, timeout=1)
    s.dtr = False           # DTR 接 SCL/GPIO9，必须保持 False
    s.rts = True            # RTS 拉低 EN 复位
    time.sleep(0.15)
    # 在释放复位之前清旧输入：释放后再 flush 可能把板子刚输出的头几行吃掉。
    s.reset_input_buffer()
    s.rts = False           # 释放复位，进入正常启动

    lines = []
    saw_end = False
    deadline = time.time() + 120
    while time.time() < deadline:
        raw = s.readline()
        if not raw:
            continue
        text = raw.decode("utf-8", "replace").rstrip("\r\n")
        lines.append(text)
        if text.startswith("FNUM:"):  # 最后一段（定点小数行）收尾
            saw_end = True
            break
    s.close()

    # newline="\n"：Windows 上默认会把 \n 翻成 \r\n，采集文件每次都被 git 判成整篇改动。
    with io.open(args.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print("captured %d lines -> %s" % (len(lines), args.out))
    if not saw_end:
        print("ERROR: timeout waiting for FNUM (self-test did not finish)", file=sys.stderr)
        return 1
    for l in lines:
        if l.startswith(("ALL:", "TAIL:", "FALL:", "WALL:", "TALL:", "DALL:", "AALL:", "RALL:",
                         "LEVELS:", "NEST:", "SWITCH:", "WIDGET:", "TOAST:", "DIALOG:", "ACC:",
                         "RADIO:", "SET:", "FAULT:", "TOASTW:", "GROUP:", "ACT:", "FNUM:")):
            print(l)


if __name__ == "__main__":
    sys.exit(main())
