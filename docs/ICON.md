# Application icon

The logo is the Scrism "S". The launcher icon is the logo on a light rounded tile,
because the logo is dark blue and would be hard to see on a dark panel without it.

| File | Use |
| --- | --- |
| `resources/desktop/icons/hicolor/<N>x<N>/apps/scrism.png` | launcher, taskbar, window; N = 16, 22, 24, 32, 48, 64, 96, 128, 192, 256, 512 |
| `resources/desktop/icons/scrism-1024.png` | master for stores, web pages and future packaging |
| `resources/icons/scrism-logo.png` | the logo alone on a transparent background, 1024 x 1024 |
| `resources/desktop/scrism.desktop` | menu entry (`Icon=scrism`, `Exec=scrism`) |

The 16 to 32 pixel sizes use a larger logo and less margin than the others so that
they stay readable.

Inside the program the PNGs are part of the resource bundle (`:/icons/app/scrism-<N>.png`)
and `icons::appIcon()` returns them as one `QIcon`. `main.cpp` sets it for the whole
application, `MainWindow` for the window, and the sidebar header shows it at 30 pixels.

`cmake --install` puts the icons in `share/icons/hicolor/` and the entry in
`share/applications/`. The portable package gets its own launcher in the packaging
phase; its `Exec` line must then point to the real `bin/scrism`.
