# Liquid Glass UI

The files in `src/components/liquid-glass/` were installed from
[bilalgursen/liquid-glass](https://github.com/bilalgursen/liquid-glass) using:

```sh
npx shadcn@4.24.1 add https://liquidglass.onemorethink.dev/r/button.json https://liquidglass.onemorethink.dev/r/tabs.json --yes
```

These upstream component/engine files are kept unchanged. Application styling is
in `src/index.css` and uses the components' documented props and classes.
UI SDK dependencies remain pinned to the installed `0.1.0-beta.13` versions.
The upstream MIT notice is included in [liquid-glass.LICENSE](liquid-glass.LICENSE).
