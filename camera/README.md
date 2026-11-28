# Dual Camera Setup (Rear 12 MP IMX363 + Front 20 MP S5K3T1)

Enables both cameras on POCO F1 under Mobian 13 using `libcamera` and GStreamer without requiring `root`.

## Prerequisites

1. **Rear camera AF fix:** apply [`../kernel-dts/01-bu64748-af-fix.patch`](../kernel-dts/01-bu64748-af-fix.patch) (fixes `bu64748` I²C address `0x0c` → `0x76`).
2. **Front camera (20 MP S5K3T1):** apply [`../kernel-dts/02-s5k3t1-front-camera.patch`](../kernel-dts/02-s5k3t1-front-camera.patch) and build [`../modules/s5k3t1/`](../modules/s5k3t1/).
3. Install userspace packages:
   ```bash
   sudo apt install gstreamer1.0-tools gstreamer1.0-libcamera gstreamer1.0-plugins-good libcamera-tools
   ```

## Install Permissions, Boot Init & CLI Helper

```bash
# Allow non-root users in `video` group to allocate DMA-BUF buffers (required by libcamera)
sudo usermod -aG video "$USER"
sudo install -m 644 99-poco-camera.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger

# Ensure IMX363 binds cleanly after BU64748 on boot
sudo install -m 644 poco-camera-init.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now poco-camera-init.service

# Install CLI photo capture helper
sudo install -m 755 poco-photo.sh /usr/local/bin/poco-photo
```

## Usage

```bash
poco-photo back              # Rear 12 MP IMX363 (3840x2400) -> ~/Pictures/poco-back-<ts>.jpg
poco-photo front             # Front 20 MP S5K3T1 (2560x1600) -> ~/Pictures/poco-front-<ts>.jpg
poco-photo both              # Capture both cameras sequentially
poco-photo back /tmp/out.jpg # Custom output path
```

> [!TIP]
> `poco-photo.sh` discards the first 14 frames (`identity eos-after=15`) so auto-exposure and white balance settle before saving the final JPEG.
