#!/usr/bin/env python3
"""Drive Temco ISP.exe exactly the way T3000 does: write AutoFlashFile.ini with
[Data] Command=1 next to ISP.exe, launch it windowless, wait for it to finish and
read the result back out of the same ini ([Data] Command=2 success / 4 failure,
plus the [LogInfo] transcript the tool appends while flashing).

usage: ispauto.py <ip> <firmware.bin> [isp_dir] [timeout_s]
"""
import os, subprocess, sys, time, configparser

ip = sys.argv[1]
fw = sys.argv[2]
isp_dir = sys.argv[3] if len(sys.argv) > 3 else r"C:\Temp\fwx"
timeout = int(sys.argv[4]) if len(sys.argv) > 4 else 900

ini = os.path.join(isp_dir, "AutoFlashFile.ini")
if os.path.exists(ini):
    os.remove(ini)

cfg = configparser.ConfigParser()
cfg.optionxform = str
cfg["Data"] = {
    "Command": "1",
    "ID": "255",
    "COM_OR_NET": "NET",
    "COMPORT": "COM1",
    "Baudrate": "19200",
    "IPAddress": ip,
    "IPPort": "502",
    "Subnote": "0",
    "SubID": "255",
    "FirmwarePath": fw,
}
with open(ini, "w", encoding="utf-16") as f:
    cfg.write(f)

print(f"[{time.strftime('%H:%M:%S')}] ini written: {ini}")
print(f"  target={ip} firmware={fw} ({os.path.getsize(fw)} bytes)")

p = subprocess.Popen([os.path.join(isp_dir, "ISP.exe")], cwd=isp_dir,
                     creationflags=0x08000000)  # CREATE_NO_WINDOW
print(f"[{time.strftime('%H:%M:%S')}] ISP started pid={p.pid} (no window)")

t0 = time.time()
cmd = "1"
while time.time() - t0 < timeout:
    time.sleep(5)
    if p.poll() is not None and cmd == "1":
        break
    try:
        with open(ini, "r", encoding="utf-16") as f:
            txt = f.read()
        for line in txt.splitlines():
            if line.startswith("Command=") and line.strip() != "Command=1":
                cmd = line.split("=", 1)[1].strip()
                break
        if cmd != "1":
            break
    except Exception:
        pass

if p.poll() is None:
    p.terminate()
elapsed = time.time() - t0

# ISP writes the final Command code just before it closes; re-read once more.
try:
    with open(ini, "r", encoding="utf-16") as f:
        for line in f.read().splitlines():
            if line.strip().startswith("Command") and "=" in line:
                v = line.split("=", 1)[1].strip()
                if v in ("2", "4"):
                    cmd = v
except Exception:
    pass

rc = {"1": "still running / no result", "2": "SUCCESS", "4": "FAILED"}.get(cmd, cmd)
print(f"[{time.strftime('%H:%M:%S')}] finished in {elapsed:.0f}s, exit={p.returncode}, Command={cmd} -> {rc}")
print("---- transcript ----")
try:
    with open(ini, "r", encoding="utf-16") as f:
        for line in f.read().splitlines():
            if "=" in line and not line.startswith("["):
                k, v = line.split("=", 1)
                if k.startswith(("AddText", "ReplaceText")):
                    print("   ", v)
except Exception as e:
    print("   (no transcript)", e)
