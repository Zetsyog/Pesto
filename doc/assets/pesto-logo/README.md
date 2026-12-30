# pesto logo files

Text is converted to outlines (JetBrains Mono Medium), so no font is needed.
Backgrounds are transparent: use `-light` on light backgrounds and `-dark` on dark ones.

| File | Use |
|---|---|
| pesto-banner-light/dark.svg | Full logo: leaf + {pesto} |
| pesto-banner.svg | Full logo that follows the page colour scheme; use it as the `<img>` fallback, since GitLab strips `<picture>` and `<source>` |
| pesto-leaf-light/dark.svg | Leaf mark only |
| pesto-wordmark-light/dark.svg | {pesto} only |
| favicon.svg | Favicon that switches to the dark colours when the browser is in dark mode |
| favicon-light/dark.svg | Fixed-colour favicon SVGs |
| favicon.ico | 16, 32, 48 px for older browsers |
| apple-touch-icon.png | 180 px, iOS home screen (opaque cream tile) |
| icon-192.png, icon-512.png, site.webmanifest | Android / PWA |

## HTML

```html
<link rel="icon" href="/favicon.ico" sizes="any">
<link rel="icon" href="/favicon.svg" type="image/svg+xml">
<link rel="apple-touch-icon" href="/apple-touch-icon.png">
<link rel="manifest" href="/site.webmanifest">
```

## README / GitLab

```markdown
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="pesto-banner-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="pesto-banner-light.svg">
  <img src="pesto-banner.svg" alt="pesto" height="96">
</picture>
```

Colours: #2F7A3B basil, #7CC266 light basil, #DCEBD3 leaf tint, #17241C ink, #F2F0E6 / #F6F4EC cream, #14201A dark.
