# com.sample.lvgl

A downloadable native app built on `lvgl-webos`, following the webOS OSE
tutorial [Developing Downloadable Native Apps](https://www.webosose.org/docs/tutorials/native-apps/developing-downloadable-native-apps/).

It needs an NDK and a device whose image contains `lvgl-webos`. The default
webOS OSE slim profile does, through the home app.

```sh
. <NDK install directory>/environment-setup-*-webos-linux*
mkdir BUILD && cd BUILD
cmake ..
make
ares-package output
ares-install --device <device> com.sample.lvgl_0.0.1_*.ipk
ares-launch --device <device> com.sample.lvgl
```

To use it as a starting point, change the app ID in `appinfo.json` and in
`src/main.c`.
